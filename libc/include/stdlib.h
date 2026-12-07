#ifndef ZENKU_LIBC_STDLIB_H
#define ZENKU_LIBC_STDLIB_H

#include <zenku.h>
#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *ptr, size_t size);
void free(void *ptr);

long atol(const char *s);
int atoi(const char *s);
int abs(int x);
int system(const char *cmd);
long labs(long x);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
long long strtoll(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);
double strtod(const char *s, char **end);
float strtof(const char *s, char **end);
double atof(const char *s);

#define RAND_MAX 2147483647
int rand(void);
void srand(unsigned int seed);

int atexit(void (*fn)(void));

char *realpath(const char *path, char *resolved);
char *getenv(const char *name);

void qsort(void *base, size_t nmemb, size_t size,
           int (*compar)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t nmemb, size_t size,
              int (*compar)(const void *, const void *));

void exit(int status) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));

#endif /* ZENKU_LIBC_STDLIB_H */
