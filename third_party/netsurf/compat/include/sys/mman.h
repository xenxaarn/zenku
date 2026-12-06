#ifndef ZENKU_COMPAT_SYS_MMAN_H
#define ZENKU_COMPAT_SYS_MMAN_H
#include <zenku.h>
#include <stddef.h>
#define MS_ASYNC 1
#define MS_INVALIDATE 2
#define MS_SYNC 4
void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
int munmap(void *addr, size_t length);
int msync(void *addr, size_t length, int flags);
int mprotect(void *addr, size_t len, int prot);
#endif
