#ifndef ZENKU_COMPAT_SYS_SELECT_H
#define ZENKU_COMPAT_SYS_SELECT_H
#include <stddef.h>
#include <sys/time.h>
typedef struct { unsigned long fds_bits[16]; } fd_set;
#define FD_ZERO(s) do { size_t __i; for (__i = 0; __i < 16; __i++) (s)->fds_bits[__i] = 0; } while (0)
#define FD_SET(d, s)   ((s)->fds_bits[(d) / 64] |= (1UL << ((d) % 64)))
#define FD_CLR(d, s)   ((s)->fds_bits[(d) / 64] &= ~(1UL << ((d) % 64)))
#define FD_ISSET(d, s) (((s)->fds_bits[(d) / 64] & (1UL << ((d) % 64))) != 0)
int select(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *timeout);
#endif
