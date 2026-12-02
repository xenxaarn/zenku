#ifndef ZENKU_DEVFS_H
#define ZENKU_DEVFS_H

#include <types.h>

struct devfs_ops {
    const char *name;
    uint32_t ino;
    int64_t (*read)(void *ctx, void *buf, size_t len);
    int64_t (*write)(void *ctx, const void *buf, size_t len);
    /* Map device memory into user space. Returns the physical base and whether
     * the mapping must bypass the cache. */
    int (*mmap)(void *ctx, uint64_t length, uint64_t offset, uint64_t *phys,
                bool *uncached);
    int (*ioctl)(void *ctx, unsigned long request, void *arg);
    /* poll(2) readiness, using the shared ZENKU_POLL* bits. */
    short (*poll)(void *ctx, short events);
};

typedef int (*devfs_dir_cb)(const char *name, uint32_t name_len, uint32_t ino,
                            uint8_t type, void *ctx);

/* Find a device by name ("null", "input/event0", ...). Returns 0 on success. */
int devfs_lookup(const char *name, const struct devfs_ops **ops);

/* Visit every node directly below `dir` ("/dev" or "/dev/input"). */
int devfs_list(const char *dir, devfs_dir_cb cb, void *ctx);

/* Queue terminal input for /dev/console readers. The bytes are returned by
 * the next read(2); an empty queue reports -EAGAIN so a blocked reader can be
 * retried. */
void devfs_console_push(const char *data, size_t len);
void devfs_console_push_eof(void);
bool devfs_console_pending(void);

/* Release device ownership held by an exiting process. The framebuffer is
 * handed back to the kernel console when its compositor goes away. */
void devfs_process_exit(int pid);

#endif /* ZENKU_DEVFS_H */
