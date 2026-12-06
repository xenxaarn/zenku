/*
 * Zenku port of NetSurf: libc compatibility shims.
 *
 * Small string / ctype / stdlib helpers that NetSurf's core expects from a
 * full libc but that Zenku's minimal libc does not yet provide.
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>

/* Note: strndup, strcasestr, strchrnul and realpath are provided by NetSurf's
 * own utils/utils.c (they are compiled in when HAVE_STRNDUP etc. are off). */

double atof(const char *s)
{
    return strtod(s, NULL);
}

int isascii(int c)
{
    return (unsigned)c < 128;
}

int toascii(int c)
{
    return c & 0x7f;
}

int isprint(int c)
{
    return c >= 0x20 && c < 0x7f;
}

int isgraph(int c)
{
    return c > 0x20 && c < 0x7f;
}

int ispunct(int c)
{
    return isgraph(c) && !isalnum(c);
}

int iscntrl(int c)
{
    return (c >= 0 && c < 0x20) || c == 0x7f;
}

int isblank(int c)
{
    return c == ' ' || c == '\t';
}

/* atexit: Zenku user processes run a single main(); NetSurf only uses this
 * to register a talloc leak report that is never wanted in production. */
int atexit(void (*fn)(void))
{
    (void)fn;
    return 0;
}

char *strerror(int errnum)
{
    switch (errnum) {
    case 0:
        return (char *)"Success";
    case ENOENT:
        return (char *)"No such file or directory";
    case EIO:
        return (char *)"Input/output error";
    case EBADF:
        return (char *)"Bad file descriptor";
    case ENOMEM:
        return (char *)"Cannot allocate memory";
    case EACCES:
        return (char *)"Permission denied";
    case EINVAL:
        return (char *)"Invalid argument";
    case ERANGE:
        return (char *)"Numerical result out of range";
    default:
        return (char *)"Unknown error";
    }
}

size_t strspn(const char *s, const char *accept)
{
    size_t n = 0;

    while (s[n] && strchr(accept, s[n])) {
        n++;
    }
    return n;
}

size_t strcspn(const char *s, const char *reject)
{
    size_t n = 0;

    while (s[n] && !strchr(reject, s[n])) {
        n++;
    }
    return n;
}

char *strpbrk(const char *s, const char *accept)
{
    for (; *s; s++) {
        if (strchr(accept, *s)) {
            return (char *)s;
        }
    }
    return NULL;
}

char *strtok_r(char *s, const char *delim, char **saveptr)
{
    char *start;

    if (!s) {
        s = *saveptr;
    }
    if (!s) {
        return NULL;
    }
    s += strspn(s, delim);
    if (*s == '\0') {
        *saveptr = s;
        return NULL;
    }
    start = s;
    s += strcspn(s, delim);
    if (*s) {
        *s = '\0';
        *saveptr = s + 1;
    } else {
        *saveptr = s;
    }
    return start;
}

char *strtok(char *s, const char *delim)
{
    static char *saveptr;

    return strtok_r(s, delim, &saveptr);
}

float strtof(const char *s, char **end)
{
    return (float)strtod(s, end);
}

static unsigned int g_rand_state = 1;

int rand(void)
{
    g_rand_state = g_rand_state * 1103515245u + 12345u;
    return (int)((g_rand_state >> 16) & 0x7fff);
}

void srand(unsigned int seed)
{
    g_rand_state = seed;
}
