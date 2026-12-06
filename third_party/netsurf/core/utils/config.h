/*
 * Zenku port of NetSurf: platform feature detection.
 *
 * This replaces NetSurf's upstream utils/config.h. It declares exactly which
 * libc facilities Zenku provides so the core can compile against the small
 * freestanding libc without pulling in host headers.
 */

#ifndef NETSURF_UTILS_CONFIG_H_
#define NETSURF_UTILS_CONFIG_H_

#include <stddef.h>

/* Missing libc functions are provided by the Zenku compatibility layer
 * (third_party/netsurf/compat); declaring them here lets NetSurf call them. */
char *strndup(const char *s, size_t n);
char *strcasestr(const char *haystack, const char *needle);
char *strchrnul(const char *s, int c);
unsigned long long strtoull(const char *s, char **end, int base);

#define HAVE_STRTOULL

/* Networking headers are provided by the compat layer. */
#define HAVE_POSIX_INET_HEADERS
#define HAVE_INETATON
#define HAVE_INETPTON
#define HAVE_UTSNAME

/* Zenku has mmap and mkdir. */
#define HAVE_MKDIR
#define HAVE_MMAP

/* Platform features we do not implement. */
#undef HAVE_SYS_SELECT
#undef HAVE_SIGPIPE
#undef HAVE_STDOUT
#undef HAVE_SCANDIR
#undef HAVE_DIRFD
#undef HAVE_UNLINKAT
#undef HAVE_FSTATAT
#undef HAVE_REGEX
#undef HAVE_EXECINFO
#undef HAVE_REALPATH
#undef HAVE_STRPTIME
#undef HAVE_STRFTIME

#define WITH_MMAP

#endif /* NETSURF_UTILS_CONFIG_H_ */
