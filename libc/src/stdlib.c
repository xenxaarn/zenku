#include <stdlib.h>
#include <string.h>

/*
 * A first-fit allocator over a contiguous brk-grown heap. Blocks form a
 * doubly-linked list in address order and free() coalesces neighbours, so
 * long-running programs (the browser) can allocate and release memory
 * indefinitely instead of leaking every allocation.
 */

#define MALLOC_ALIGN 16
#define MALLOC_CHUNK (64 * 1024)
#define MIN_SPLIT    32

struct block {
    size_t size;          /* usable payload bytes */
    struct block *next;
    struct block *prev;
    int free;
};

/* Header size rounded up so payloads stay 16-byte aligned. */
#define BLOCK_HDR \
    ((size_t)((sizeof(struct block) + MALLOC_ALIGN - 1) & \
              ~(size_t)(MALLOC_ALIGN - 1)))

static struct block *g_head;
static struct block *g_tail;
static unsigned char *g_base;
static unsigned char *g_brk;

static size_t align_up(size_t value)
{
    return (value + MALLOC_ALIGN - 1) & ~(size_t)(MALLOC_ALIGN - 1);
}

/* Carve `size` bytes off the front of a free block, leaving a tail. */
static void split_block(struct block *b, size_t size)
{
    if (b->size >= size + BLOCK_HDR + MIN_SPLIT) {
        struct block *nb =
            (struct block *)((unsigned char *)b + BLOCK_HDR + size);

        nb->size = b->size - size - BLOCK_HDR;
        nb->free = 1;
        nb->prev = b;
        nb->next = b->next;
        if (b->next) {
            b->next->prev = nb;
        } else {
            g_tail = nb;
        }
        b->next = nb;
        b->size = size;
    }
}

/* Grow the heap by at least `size` bytes and return the new (free) block. */
static struct block *heap_extend(size_t size)
{
    size_t chunk = size + BLOCK_HDR;
    unsigned char *want;
    unsigned char *got;
    struct block *b;

    if (chunk < MALLOC_CHUNK) {
        chunk = MALLOC_CHUNK;
    }
    if (!g_base) {
        g_base = (unsigned char *)(uintptr_t)sys_brk(0);
        if ((long)(intptr_t)g_base <= 0) {
            g_base = 0;
            return 0;
        }
        g_brk = g_base;
    }
    want = g_brk + chunk;
    got = (unsigned char *)(uintptr_t)sys_brk(want);
    if (got < want) {
        return 0;
    }

    /* brk only reserves the address range; touch each page so the pages are
     * present. Kernel reads into a fresh heap buffer are range-checked and
     * would otherwise fail with EFAULT. */
    for (unsigned char *p = g_brk; p < want; p += 4096) {
        *p = 0;
    }
    *(want - 1) = 0;

    b = (struct block *)g_brk;
    b->size = chunk - BLOCK_HDR;
    b->free = 1;
    b->next = 0;
    b->prev = g_tail;
    if (g_tail) {
        g_tail->next = b;
    } else {
        g_head = b;
    }
    g_tail = b;
    g_brk = want;

    /* Merge into the previous block when it is already free. */
    if (b->prev && b->prev->free) {
        struct block *p = b->prev;

        p->size += BLOCK_HDR + b->size;
        p->next = 0;
        g_tail = p;
        b = p;
    }
    return b;
}

void *malloc(size_t size)
{
    struct block *b;

    if (size == 0) {
        size = 1;
    }
    size = align_up(size);

    for (b = g_head; b; b = b->next) {
        if (b->free && b->size >= size) {
            split_block(b, size);
            b->free = 0;
            return (unsigned char *)b + BLOCK_HDR;
        }
    }

    b = heap_extend(size);
    if (!b) {
        return 0;
    }
    split_block(b, size);
    b->free = 0;
    return (unsigned char *)b + BLOCK_HDR;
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
    struct block *b;

    if (!ptr) {
        return;
    }
    b = (struct block *)((unsigned char *)ptr - BLOCK_HDR);
    b->free = 1;

    /* Merge with the following block when it is free. */
    if (b->next && b->next->free) {
        b->size += BLOCK_HDR + b->next->size;
        b->next = b->next->next;
        if (b->next) {
            b->next->prev = b;
        } else {
            g_tail = b;
        }
    }
    /* Merge into the previous block when it is free. */
    if (b->prev && b->prev->free) {
        struct block *p = b->prev;

        p->size += BLOCK_HDR + b->size;
        p->next = b->next;
        if (b->next) {
            b->next->prev = p;
        } else {
            g_tail = p;
        }
    }
}

void *realloc(void *ptr, size_t size)
{
    struct block *b;
    void *next;

    if (!ptr) {
        return malloc(size);
    }
    if (size == 0) {
        free(ptr);
        return 0;
    }

    b = (struct block *)((unsigned char *)ptr - BLOCK_HDR);
    if (b->size >= align_up(size)) {
        return ptr;
    }
    next = malloc(size);
    if (!next) {
        return 0;
    }
    memcpy(next, ptr, b->size);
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

unsigned long long strtoull(const char *s, char **end, int base)
{
    const char *p = s;
    unsigned long long v = 0;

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
        v = v * (unsigned long long)base + (unsigned long long)d;
        p++;
    }
    if (end) {
        *end = (char *)p;
    }
    return v;
}

long long strtoll(const char *s, char **end, int base)
{
    const char *p = s;
    int neg = 0;
    unsigned long long v;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
        p++;
    }
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
    }
    v = strtoull(s, end, base);
    return neg ? -(long long)v : (long long)v;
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

int system(const char *cmd)
{
    (void)cmd;
    return -1;
}

double atof(const char *s)
{
    double v = 0;
    int sign = 1;
    int frac = 0;
    double scale = 0.1;
    int exp = 0;
    int esign = 1;

    while (*s == ' ' || *s == '\t' || *s == '\n') {
        s++;
    }
    if (*s == '-') {
        sign = -1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            v += (*s - '0') * scale;
            scale *= 0.1;
            s++;
        }
    }
    if (*s == 'e' || *s == 'E') {
        s++;
        if (*s == '-') {
            esign = -1;
            s++;
        } else if (*s == '+') {
            s++;
        }
        while (*s >= '0' && *s <= '9') {
            exp = exp * 10 + (*s - '0');
            s++;
        }
    }
    while (exp-- > 0) {
        v = esign > 0 ? v * 10 : v / 10;
    }
    (void)frac;
    return sign * v;
}
