#ifndef ZENKU_LIBC_STRINGS_H
#define ZENKU_LIBC_STRINGS_H

#include <zenku.h>
#include <stddef.h>

int strcasecmp(const char *a, const char *b);
int strncasecmp(const char *a, const char *b, size_t n);

#endif /* ZENKU_LIBC_STRINGS_H */
