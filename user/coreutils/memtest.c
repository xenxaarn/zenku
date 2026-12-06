#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zenku.h>

/*
 * malloc/free stress test. It fills many blocks with per-block patterns,
 * frees half, reallocates into the holes, verifies every pattern survived,
 * then hammers one large allocation in a loop to confirm freed space is
 * coalesced and reused rather than growing the heap forever.
 */

#define N 256

static unsigned char *g_ptr[N];
static unsigned g_size[N];

int main(long argc, char **argv)
{
    int ok = 1;
    long brk_before;
    long brk_after;

    (void)argc;
    (void)argv;

    for (int i = 0; i < N; i++) {
        g_size[i] = 1u + (unsigned)((i * 37) % 4000);
        g_ptr[i] = (unsigned char *)malloc(g_size[i]);
        if (!g_ptr[i]) {
            printf("memtest: malloc %d failed\n", i);
            return 1;
        }
        memset(g_ptr[i], i & 0xff, g_size[i]);
    }

    for (int i = 0; i < N; i += 2) {
        free(g_ptr[i]);
        g_ptr[i] = 0;
    }
    for (int i = 0; i < N; i += 2) {
        g_ptr[i] = (unsigned char *)malloc(g_size[i]);
        if (!g_ptr[i]) {
            printf("memtest: reuse %d failed\n", i);
            return 1;
        }
        memset(g_ptr[i], i & 0xff, g_size[i]);
    }

    for (int i = 0; i < N && ok; i++) {
        for (unsigned j = 0; j < g_size[i]; j++) {
            if (g_ptr[i][j] != (unsigned char)(i & 0xff)) {
                ok = 0;
                break;
            }
        }
    }

    for (int i = 0; i < N; i++) {
        free(g_ptr[i]);
    }

    /* Repeated large alloc/free must reuse one block, not grow the break. */
    {
        void *p = malloc(100000);
        free(p);
    }
    brk_before = sys_brk(0);
    for (int r = 0; r < 1000; r++) {
        void *big = malloc(100000);

        if (big) {
            free(big);
        }
    }
    brk_after = sys_brk(0);

    printf("memtest: patterns %s\n", ok ? "ok" : "BAD");
    printf("memtest: reuse %s (brk %ld -> %ld)\n",
           (brk_after - brk_before < 4096) ? "ok" : "BAD",
           brk_before, brk_after);
    return ok ? 0 : 1;
}
