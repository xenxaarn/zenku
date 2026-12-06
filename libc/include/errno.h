#ifndef ZENKU_LIBC_ERRNO_H
#define ZENKU_LIBC_ERRNO_H

extern int errno;

#define EPERM    1
#define ENOENT   2
#define ESRCH    3
#define EIO      5
#define ENOEXEC  8
#define EBADF    9
#define ECHILD   10
#define EAGAIN   11
#define ENOMEM   12
#define EFAULT   14
#define EBUSY    16
#define ENODEV   19
#define ENOTDIR  20
#define EISDIR   21
#define EINVAL   22
#define ENFILE   23
#define EMFILE   24
#define ENOTTY   25
#define ENOSPC   28
#define EROFS    30
#define EPIPE    32
#define ERANGE   34
#define ENAMETOOLONG 36
#define ENOSYS   38
#define EEXIST   17
#define ENOTEMPTY 39
#define ELOOP    40
#define EACCES   13
#define ENOTSUP  95
#define EAFNOSUPPORT 97
#define EPROTONOSUPPORT 93
#define EILSEQ   84
#define ENETUNREACH 101
#define ECONNABORTED 103
#define ECONNRESET 104
#define ETIMEDOUT 110
#define ECONNREFUSED 111
#define EHOSTUNREACH 113
#define EALREADY 114
#define EINPROGRESS 115

#endif /* ZENKU_LIBC_ERRNO_H */
