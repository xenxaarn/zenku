#ifndef ZENKU_PTY_H
#define ZENKU_PTY_H

#include <types.h>

/*
 * Pseudo terminals. The master end is driven by a terminal client; the slave
 * end is attached to a shell as stdin/stdout/stderr. Input written to the
 * master is line-disciplined (echo, erase, Ctrl-C/Ctrl-D) and completed lines
 * are delivered to the slave. Everything the slave writes goes back to the
 * master for rendering.
 */

#define PTY_OUTPUT_CAPACITY 8192
#define PTY_INPUT_CAPACITY  2048
#define PTY_LINE_MAX        256

struct pty;

struct pty *pty_create(void);

/* Track one file descriptor on either end (master = true when master). */
void pty_ref(struct pty *pty, bool master);
void pty_release(struct pty *pty, bool master);

int64_t pty_read(struct pty *pty, bool master, void *buf, size_t len);
int64_t pty_write(struct pty *pty, bool master, const void *buf, size_t len);
short pty_poll(struct pty *pty, bool master, short events);

#endif /* ZENKU_PTY_H */
