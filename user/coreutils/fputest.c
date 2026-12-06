#include <stdio.h>
#include <zenku.h>

/*
 * Floating-point smoke test. Two processes hammer the FPU at the same time so
 * the timer preempts one in the middle of a calculation; if the kernel failed
 * to save and restore the vector state, the results would be wrong.
 */

static double harmonic(int n, int reps)
{
    double x = 0.0;

    for (int r = 0; r < reps; r++) {
        x = 0.0;
        for (int i = 1; i <= n; i++) {
            x += 1.0 / (double)i;
        }
    }
    return x;
}

int main(long argc, char **argv)
{
    long pid;

    (void)argc;
    (void)argv;

    pid = sys_fork();
    if (pid == 0) {
        double y = harmonic(500, 40000);
        long v = (long)(y * 1000.0);

        printf("fputest: child H500=%ld %s\n", v, v == 6792 ? "ok" : "BAD");
        sys_exit(0);
    }

    {
        double x = harmonic(1000, 20000);
        long v = (long)(x * 1000.0);

        sys_wait4(pid, 0, 0);
        printf("fputest: parent H1000=%ld %s\n", v, v == 7485 ? "ok" : "BAD");
    }
    return 0;
}
