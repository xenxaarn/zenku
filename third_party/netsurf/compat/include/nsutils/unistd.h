#ifndef ZENKU_COMPAT_NSU_UNISTD_H
#define ZENKU_COMPAT_NSU_UNISTD_H
#include <stddef.h>
#include <sys/types.h>
ssize_t nsu_pread(int fd, void *buf, size_t count, off_t offset);
ssize_t nsu_pwrite(int fd, const void *buf, size_t count, off_t offset);
#endif
