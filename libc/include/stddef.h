#ifndef ZENKU_STDDEF_H
#define ZENKU_STDDEF_H

#include <types.h>

typedef __PTRDIFF_TYPE__ ptrdiff_t;

#ifndef offsetof
#define offsetof(type, member) __builtin_offsetof(type, member)
#endif

#endif /* ZENKU_STDDEF_H */
