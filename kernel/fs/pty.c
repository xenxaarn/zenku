#include <errno.h>
#include <process.h>
#include <pty.h>
#include <string.h>
#include <zenku_abi.h>

#define PTY_MAX 8

struct pty {
    bool used;
    unsigned master_fds;
    unsigned slave_fds;
    bool master_open;
    bool slave_open;
    size_t out_head;
    size_t out_tail;
    size_t out_count;
    uint8_t out[PTY_OUTPUT_CAPACITY];
    size_t in_head;
    size_t in_tail;
    size_t in_count;
    uint8_t in[PTY_INPUT_CAPACITY];
    char line[PTY_LINE_MAX];
    size_t line_len;
};

static struct pty g_ptys[PTY_MAX];

static void out_put(struct pty *pty, char c)
{
    if (pty->out_count >= PTY_OUTPUT_CAPACITY) {
        return; /* drop when the client is not draining */
    }
    pty->out[pty->out_tail] = (uint8_t)c;
    pty->out_tail = (pty->out_tail + 1) % PTY_OUTPUT_CAPACITY;
    pty->out_count++;
}

static void out_write(struct pty *pty, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        out_put(pty, data[i]);
    }
}

static void in_put(struct pty *pty, char c)
{
    if (pty->in_count >= PTY_INPUT_CAPACITY) {
        return;
    }
    pty->in[pty->in_tail] = (uint8_t)c;
    pty->in_tail = (pty->in_tail + 1) % PTY_INPUT_CAPACITY;
    pty->in_count++;
}

static void line_commit(struct pty *pty)
{
    for (size_t i = 0; i < pty->line_len; i++) {
        in_put(pty, pty->line[i]);
    }
    in_put(pty, '\n');
    pty->line_len = 0;
}

struct pty *pty_create(void)
{
    for (unsigned i = 0; i < PTY_MAX; i++) {
        if (!g_ptys[i].used) {
            memset(&g_ptys[i], 0, sizeof(g_ptys[i]));
            g_ptys[i].used = true;
            g_ptys[i].master_open = true;
            g_ptys[i].slave_open = true;
            return &g_ptys[i];
        }
    }
    return NULL;
}

void pty_ref(struct pty *pty, bool master)
{
    if (!pty || !pty->used) {
        return;
    }
    if (master) {
        pty->master_fds++;
    } else {
        pty->slave_fds++;
    }
}

void pty_release(struct pty *pty, bool master)
{
    if (!pty || !pty->used) {
        return;
    }
    if (master) {
        if (pty->master_fds > 0) {
            pty->master_fds--;
        }
        if (pty->master_fds == 0) {
            pty->master_open = false;
        }
    } else {
        if (pty->slave_fds > 0) {
            pty->slave_fds--;
        }
        if (pty->slave_fds == 0) {
            pty->slave_open = false;
        }
    }
    if (pty->master_fds == 0 && pty->slave_fds == 0) {
        memset(pty, 0, sizeof(*pty));
    }
    process_wake_io();
}

int64_t pty_read(struct pty *pty, bool master, void *buf, size_t len)
{
    uint8_t *dst = buf;
    size_t n = 0;

    if (!pty || !pty->used || (!buf && len)) {
        return -EINVAL;
    }

    if (master) {
        while (n < len && pty->out_count > 0) {
            dst[n++] = pty->out[pty->out_head];
            pty->out_head = (pty->out_head + 1) % PTY_OUTPUT_CAPACITY;
            pty->out_count--;
        }
        if (n == 0 && !pty->slave_open) {
            return 0; /* shell exited */
        }
    } else {
        while (n < len && pty->in_count > 0) {
            dst[n++] = pty->in[pty->in_head];
            pty->in_head = (pty->in_head + 1) % PTY_INPUT_CAPACITY;
            pty->in_count--;
        }
        if (n == 0 && !pty->master_open) {
            return 0;
        }
    }
    if (n == 0) {
        return -EAGAIN;
    }
    return (int64_t)n;
}

int64_t pty_write(struct pty *pty, bool master, const void *buf, size_t len)
{
    const char *src = buf;

    if (!pty || !pty->used || (!buf && len)) {
        return -EINVAL;
    }

    if (!master) {
        size_t room = PTY_OUTPUT_CAPACITY - pty->out_count;

        if (len > room) {
            len = room;
        }
        out_write(pty, src, len);
        if (len) {
            process_wake_io();
        }
        return (int64_t)len;
    }

    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)src[i];

        if (c == '\r' || c == '\n') {
            line_commit(pty);
            out_put(pty, '\n');
        } else if (c == 0x7F || c == '\b') {
            if (pty->line_len > 0) {
                pty->line_len--;
                out_write(pty, "\b \b", 3);
            }
        } else if (c == 3) { /* Ctrl-C */
            pty->line_len = 0;
            out_write(pty, "^C\n", 3);
        } else if (c == 4) { /* Ctrl-D */
            if (pty->line_len == 0) {
                in_put(pty, 4);
            } else {
                line_commit(pty);
                out_put(pty, '\n');
            }
        } else if (c == '\t') {
            if (pty->line_len + 1 < PTY_LINE_MAX) {
                pty->line[pty->line_len++] = ' ';
                out_put(pty, ' ');
            }
        } else if (c >= 32 && c <= 126) {
            if (pty->line_len + 1 < PTY_LINE_MAX) {
                pty->line[pty->line_len++] = (char)c;
                out_put(pty, (char)c);
            }
        }
    }
    process_wake_io();
    return (int64_t)len;
}

short pty_poll(struct pty *pty, bool master, short events)
{
    short revents = 0;

    if (!pty || !pty->used) {
        return ZENKU_POLLERR;
    }

    if (master) {
        if ((events & ZENKU_POLLIN) &&
            (pty->out_count > 0 || !pty->slave_open)) {
            revents |= ZENKU_POLLIN;
        }
        if ((events & ZENKU_POLLOUT) &&
            pty->out_count < PTY_OUTPUT_CAPACITY) {
            revents |= ZENKU_POLLOUT;
        }
        if (!pty->slave_open) {
            revents |= ZENKU_POLLHUP;
        }
    } else {
        if ((events & ZENKU_POLLIN) &&
            (pty->in_count > 0 || !pty->master_open)) {
            revents |= ZENKU_POLLIN;
        }
        if ((events & ZENKU_POLLOUT) &&
            pty->out_count < PTY_OUTPUT_CAPACITY) {
            revents |= ZENKU_POLLOUT;
        }
        if (!pty->master_open) {
            revents |= ZENKU_POLLHUP;
        }
    }
    return revents;
}
