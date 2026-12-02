#include <errno.h>
#include <pipe.h>
#include <process.h>
#include <string.h>
#include <types.h>
#include <zenku_abi.h>

struct pipe {
    bool used;
    unsigned refs;
    unsigned readers;
    unsigned writers;
    size_t head;
    size_t tail;
    size_t count;
    uint8_t buf[PIPE_CAPACITY];
};

static struct pipe g_pipes[PIPE_MAX];

struct pipe *pipe_create(void)
{
    for (unsigned i = 0; i < PIPE_MAX; i++) {
        if (!g_pipes[i].used) {
            memset(&g_pipes[i], 0, sizeof(g_pipes[i]));
            g_pipes[i].used = true;
            return &g_pipes[i];
        }
    }
    return NULL;
}

void pipe_add_end(struct pipe *pipe, bool write_end)
{
    if (!pipe) {
        return;
    }
    pipe->refs++;
    if (write_end) {
        pipe->writers++;
    } else {
        pipe->readers++;
    }
}

void pipe_drop_end(struct pipe *pipe, bool write_end)
{
    if (!pipe || !pipe->used) {
        return;
    }
    if (write_end && pipe->writers) {
        pipe->writers--;
    } else if (!write_end && pipe->readers) {
        pipe->readers--;
    }
    if (pipe->refs) {
        pipe->refs--;
    }
    if (pipe->refs == 0) {
        pipe->used = false;
    }
}

int64_t pipe_read(struct pipe *pipe, void *buf, size_t len)
{
    size_t n = 0;

    if (!pipe || !pipe->used || !buf) {
        return -EBADF;
    }
    if (pipe->count == 0) {
        return pipe->writers ? -EAGAIN : 0;
    }

    while (n < len && pipe->count > 0) {
        ((uint8_t *)buf)[n++] = pipe->buf[pipe->head];
        pipe->head = (pipe->head + 1) % PIPE_CAPACITY;
        pipe->count--;
    }
    return (int64_t)n;
}

int64_t pipe_write(struct pipe *pipe, const void *buf, size_t len)
{
    size_t n = 0;

    if (!pipe || !pipe->used || !buf) {
        return -EBADF;
    }
    if (pipe->readers == 0) {
        return -EPIPE;
    }
    if (pipe->count == PIPE_CAPACITY) {
        return -EAGAIN;
    }

    while (n < len && pipe->count < PIPE_CAPACITY) {
        pipe->buf[pipe->tail] = ((const uint8_t *)buf)[n++];
        pipe->tail = (pipe->tail + 1) % PIPE_CAPACITY;
        pipe->count++;
    }
    if (n) {
        process_wake_io();
    }
    return (int64_t)n;
}

short pipe_poll(struct pipe *pipe, bool write_end, short events)
{
    short revents = 0;

    if (!pipe || !pipe->used) {
        return ZENKU_POLLERR;
    }
    if (write_end) {
        if (pipe->readers == 0) {
            return ZENKU_POLLERR;
        }
        if ((events & ZENKU_POLLOUT) && pipe->count < PIPE_CAPACITY) {
            revents |= ZENKU_POLLOUT;
        }
    } else {
        if ((events & ZENKU_POLLIN) && pipe->count > 0) {
            revents |= ZENKU_POLLIN;
        }
        if (pipe->writers == 0) {
            /* EOF is reported as readable so readers do not block forever. */
            revents |= ZENKU_POLLIN;
        }
    }
    return revents;
}
