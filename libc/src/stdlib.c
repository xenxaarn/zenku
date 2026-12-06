#include <stdlib.h>
#include <string.h>

#define MALLOC_ALIGN 16
#define MALLOC_MAGIC 0x5a454e4bu

struct malloc_header {
    size_t size;
    unsigned int magic;
    unsigned int reserved;
};

static unsigned char *g_heap_start;
static unsigned char *g_heap_break;
static unsigned char *g_heap_end;

static size_t align_up(size_t value)
{
    return (value + MALLOC_ALIGN - 1) & ~(size_t)(MALLOC_ALIGN - 1);
}

static int heap_ready(void)
{
    if (g_heap_start) {
        return 0;
    }

    g_heap_start = (unsigned char *)(uintptr_t)sys_brk(0);
    if ((long)(intptr_t)g_heap_start <= 0) {
        g_heap_start = 0;
        return -1;
    }
    g_heap_break = g_heap_start;
    g_heap_end = g_heap_start;
    return 0;
}

void *malloc(size_t size)
{
    struct malloc_header *header;
    size_t need;

    if (size == 0) {
        size = 1;
    }
    if (heap_ready() < 0) {
        return 0;
    }

    need = sizeof(*header) + align_up(size);
    if (g_heap_break + need > g_heap_end) {
        unsigned char *want = g_heap_break + need;
        unsigned char *got = (unsigned char *)(uintptr_t)sys_brk(want);

        if (got < want) {
            return 0;
        }
        g_heap_end = got;
    }

    header = (struct malloc_header *)g_heap_break;
    header->size = size;
    header->magic = MALLOC_MAGIC;
    header->reserved = 0;
    g_heap_break += need;
    return header + 1;
}

void *calloc(size_t count, size_t size)
{
    size_t total;
    void *ptr;

    if (count && size > (size_t)-1 / count) {
        return 0;
    }
    total = count * size;
    ptr = malloc(total);
    if (ptr) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void free(void *ptr)
{
    struct malloc_header *header;

    if (!ptr) {
        return;
    }
    header = (struct malloc_header *)ptr - 1;
    if (header->magic == MALLOC_MAGIC) {
        header->magic = 0;
    }
}

void *realloc(void *ptr, size_t size)
{
    struct malloc_header *header;
    void *next;

    if (!ptr) {
        return malloc(size);
    }
    if (size == 0) {
        free(ptr);
        return 0;
    }

    header = (struct malloc_header *)ptr - 1;
    if (header->magic != MALLOC_MAGIC || header->size >= size) {
        return ptr;
    }
    next = malloc(size);
    if (!next) {
        return 0;
    }
    memcpy(next, ptr, header->size);
    free(ptr);
    return next;
}

long atol(const char *s)
{
    long value = 0;
    int negative = 0;

    while (*s == ' ' || *s == '\t' || *s == '\n') {
        s++;
    }
    if (*s == '-' || *s == '+') {
        negative = *s == '-';
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        value = value * 10 + (*s - '0');
        s++;
    }
    return negative ? -value : value;
}

int atoi(const char *s)
{
    return (int)atol(s);
}

int abs(int x)
{
    return x < 0 ? -x : x;
}

long labs(long x)
{
    return x < 0 ? -x : x;
}

static int digit_value(int c, int base)
{
    int d;

    if (c >= '0' && c <= '9') {
        d = c - '0';
    } else if (c >= 'a' && c <= 'z') {
        d = c - 'a' + 10;
    } else if (c >= 'A' && c <= 'Z') {
        d = c - 'A' + 10;
    } else {
        return -1;
    }
    return d < base ? d : -1;
}

unsigned long strtoul(const char *s, char **end, int base)
{
    const char *p = s;
    unsigned long v = 0;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    if (*p == '+' || *p == '-') {
        p++;
    }
    if (base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        } else if (p[0] == '0') {
            base = 8;
        } else {
            base = 10;
        }
    } else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    }
    for (;;) {
        int d = digit_value((unsigned char)*p, base);

        if (d < 0) {
            break;
        }
        v = v * (unsigned long)base + (unsigned long)d;
        p++;
    }
    if (end) {
        *end = (char *)p;
    }
    return v;
}

long strtol(const char *s, char **end, int base)
{
    const char *p = s;
    int neg = 0;
    unsigned long v;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
    }
    v = strtoul(s, end, base);
    return neg ? -(long)v : (long)v;
}

double strtod(const char *s, char **end)
{
    const char *p = s;
    int neg = 0;
    double v = 0.0;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        v = v * 10.0 + (double)(*p - '0');
        p++;
    }
    if (*p == '.') {
        double scale = 0.1;

        p++;
        while (*p >= '0' && *p <= '9') {
            v += (double)(*p - '0') * scale;
            scale *= 0.1;
            p++;
        }
    }
    if (*p == 'e' || *p == 'E') {
        int esign = 1;
        int e = 0;
        double scale = 1.0;

        p++;
        if (*p == '+' || *p == '-') {
            esign = (*p == '-') ? -1 : 1;
            p++;
        }
        while (*p >= '0' && *p <= '9') {
            e = e * 10 + (*p - '0');
            p++;
        }
        for (int i = 0; i < e; i++) {
            scale *= 10.0;
        }
        v = esign > 0 ? v * scale : v / scale;
    }
    if (end) {
        *end = (char *)p;
    }
    return neg ? -v : v;
}

void *bsearch(const void *key, const void *base, size_t nmemb, size_t size,
              int (*compar)(const void *, const void *))
{
    size_t lo = 0;
    size_t hi = nmemb;

    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *p = (const char *)base + mid * size;
        int c = compar(key, p);

        if (c == 0) {
            return (void *)p;
        }
        if (c < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return NULL;
}

static void swap_bytes(char *a, char *b, size_t size)
{
    while (size--) {
        char t = *a;

        *a++ = *b;
        *b++ = t;
    }
}

/* Shell sort: no recursion, stable enough for CSS rule ordering, and simple
 * to reason about in a freestanding libc. */
void qsort(void *base, size_t nmemb, size_t size,
           int (*compar)(const void *, const void *))
{
    char *b = (char *)base;

    if (nmemb < 2 || size == 0) {
        return;
    }
    for (size_t gap = nmemb / 2; gap > 0; gap /= 2) {
        for (size_t i = gap; i < nmemb; i++) {
            size_t j = i;

            while (j >= gap &&
                   compar(b + (j - gap) * size, b + j * size) > 0) {
                swap_bytes(b + (j - gap) * size, b + j * size, size);
                j -= gap;
            }
        }
    }
}

void exit(int status)
{
    sys_exit(status);
    __builtin_unreachable();
}

void abort(void)
{
    exit(134);
}
