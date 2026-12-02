#include <console.h>
#include <devfs.h>
#include <errno.h>
#include <ext2.h>
#include <fb.h>
#include <input.h>
#include <kio.h>
#include <mouse.h>
#include <process.h>
#include <string.h>
#include <types.h>
#include <zenku_abi.h>

#define CONSOLE_INPUT_MAX 512

static char g_console_input[CONSOLE_INPUT_MAX];
static unsigned g_console_head;
static unsigned g_console_tail;
static bool g_console_eof;

/* PID of the process that mapped /dev/fb0, or -1 when nobody owns it. */
static int g_fb_owner = -1;

void devfs_process_exit(int pid)
{
    if (pid < 0 || pid != g_fb_owner) {
        return;
    }
    g_fb_owner = -1;
    mouse_cursor_hide();
    fb_set_user_owned(false);
}

void devfs_console_push(const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned next = (g_console_head + 1) % CONSOLE_INPUT_MAX;

        if (next == g_console_tail) {
            break; /* drop on overflow */
        }
        g_console_input[g_console_head] = data[i];
        g_console_head = next;
    }
    process_wake_io();
}

void devfs_console_push_eof(void)
{
    g_console_eof = true;
    process_wake_io();
}

bool devfs_console_pending(void)
{
    return g_console_head != g_console_tail || g_console_eof;
}

static int64_t null_read(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    (void)len;
    return 0;
}

static int64_t null_write(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    return (int64_t)len;
}

static int64_t zero_read(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    memset(buf, 0, len);
    return (int64_t)len;
}

static int64_t discard_write(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    return (int64_t)len;
}

static int64_t console_read(void *ctx, void *buf, size_t len)
{
    size_t count = 0;

    (void)ctx;
    if (len == 0) {
        return 0;
    }

    while (count < len && g_console_tail != g_console_head) {
        ((char *)buf)[count++] = g_console_input[g_console_tail];
        g_console_tail = (g_console_tail + 1) % CONSOLE_INPUT_MAX;
    }
    if (count > 0) {
        return (int64_t)count;
    }
    if (g_console_eof) {
        g_console_eof = false;
        return 0;
    }
    return -EAGAIN;
}

static int64_t console_write(void *ctx, const void *buf, size_t len)
{
    const char *text = buf;

    (void)ctx;
    for (size_t i = 0; i < len; i++) {
        console_putc(text[i]);
    }
    return (int64_t)len;
}

static int64_t serial_read(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    (void)len;
    return 0;
}

static int64_t serial_dev_write(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    serial_write((const char *)buf, len);
    return (int64_t)len;
}

static int64_t fb_read(void *ctx, void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    (void)len;
    return -EINVAL;
}

static int64_t fb_write(void *ctx, const void *buf, size_t len)
{
    (void)ctx;
    (void)buf;
    (void)len;
    return -EINVAL;
}

static int fb_ioctl(void *ctx, unsigned long request, void *arg)
{
    (void)ctx;
    if (request != ZENKU_FBIO_GET_INFO || !arg) {
        return -EINVAL;
    }
    return fb_get_info((struct zenku_fb_info *)arg) == 0 ? 0 : -ENODEV;
}

static int fb_mmap(void *ctx, uint64_t length, uint64_t offset, uint64_t *phys,
                   bool *uncached)
{
    struct zenku_fb_info info;
    struct process *p = process_current();
    uint64_t limit;

    (void)ctx;
    if (!phys || !uncached || offset != 0) {
        return -EINVAL;
    }
    if (fb_get_info(&info) != 0) {
        return -ENODEV;
    }
    /* pad the usable size up to a page so the mapping covers the last row */
    limit = ((uint64_t)info.size + 4095) & ~4095ull;
    if (length == 0 || length > limit) {
        return -EINVAL;
    }
    *phys = fb_phys_addr();
    *uncached = true;
    g_fb_owner = p ? p->pid : 0;
    fb_set_user_owned(true);
    return 0;
}

static short fb_poll(void *ctx, short events)
{
    (void)ctx;
    return (events & ZENKU_POLLOUT) ? ZENKU_POLLOUT : 0;
}

static int64_t key_read(void *ctx, void *buf, size_t len)
{
    struct zenku_input_event event;

    (void)ctx;
    if (!buf || len < sizeof(event)) {
        return -EINVAL;
    }
    if (input_read_key(&event) != 0) {
        return -EAGAIN;
    }
    memcpy(buf, &event, sizeof(event));
    return (int64_t)sizeof(event);
}

static int64_t mouse_read(void *ctx, void *buf, size_t len)
{
    struct zenku_input_event event;

    (void)ctx;
    if (!buf || len < sizeof(event)) {
        return -EINVAL;
    }
    if (input_read_mouse(&event) != 0) {
        return -EAGAIN;
    }
    memcpy(buf, &event, sizeof(event));
    return (int64_t)sizeof(event);
}

static short key_poll(void *ctx, short events)
{
    (void)ctx;
    return input_poll(false, events);
}

static short mouse_dev_poll(void *ctx, short events)
{
    (void)ctx;
    return input_poll(true, events);
}

static const struct devfs_ops g_devices[] = {
    { "console",       0x1000, console_read, console_write, NULL, NULL, NULL },
    { "tty0",          0x1001, console_read, console_write, NULL, NULL, NULL },
    { "ttyS0",         0x1002, serial_read,  serial_dev_write, NULL, NULL, NULL },
    { "null",          0x1003, null_read,    null_write,    NULL, NULL, NULL },
    { "zero",          0x1004, zero_read,    discard_write, NULL, NULL, NULL },
    { "fb0",           0x1005, fb_read,      fb_write,      fb_mmap, fb_ioctl,
      fb_poll },
    { "input/event0",  0x1006, key_read,     NULL,          NULL, NULL, key_poll },
    { "input/mouse0",  0x1007, mouse_read,   NULL,          NULL, NULL,
      mouse_dev_poll },
};

#define DEVICE_COUNT (sizeof(g_devices) / sizeof(g_devices[0]))

int devfs_lookup(const char *name, const struct devfs_ops **ops)
{
    if (!name || !ops) {
        return -1;
    }

    for (unsigned i = 0; i < DEVICE_COUNT; i++) {
        if (strcmp(name, g_devices[i].name) == 0) {
            *ops = &g_devices[i];
            return 0;
        }
    }
    return -1;
}

int devfs_list(const char *dir, devfs_dir_cb cb, void *ctx)
{
    bool input_dir;
    bool emitted_input = false;

    if (!cb || !dir) {
        return -1;
    }
    if (strcmp(dir, "/dev/input") == 0 || strcmp(dir, "/dev/input/") == 0) {
        input_dir = true;
    } else if (strcmp(dir, "/dev") == 0 || strcmp(dir, "/dev/") == 0) {
        input_dir = false;
    } else {
        return -1;
    }

    for (unsigned i = 0; i < DEVICE_COUNT; i++) {
        const char *name = g_devices[i].name;
        const char *slash = name;
        int rc;

        while (*slash && *slash != '/') {
            slash++;
        }
        if (*slash == '\0') {
            slash = NULL;
        }

        if (input_dir) {
            if (!slash) {
                continue;
            }
            rc = cb(slash + 1, (uint32_t)strlen(slash + 1),
                    g_devices[i].ino, EXT2_FT_CHRDEV, ctx);
        } else if (slash) {
            if (!emitted_input) {
                rc = cb("input", 5, 0x0FFE, EXT2_FT_DIR, ctx);
                emitted_input = true;
            } else {
                continue;
            }
        } else {
            rc = cb(name, (uint32_t)strlen(name), g_devices[i].ino,
                    EXT2_FT_CHRDEV, ctx);
        }
        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}
