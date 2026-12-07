#include <math.h>

/* Minimal libm for userland ports. Accuracy is a few ulp for the ranges the
 * desktop programs and Doom use; this is not a correctly rounded library. */

double fabs(double x)
{
    return x < 0 ? -x : x;
}

float fabsf(float x)
{
    return x < 0 ? -x : x;
}

double floor(double x)
{
    long long t = (long long)x;

    if ((double)t > x) {
        t--;
    }
    return (double)t;
}

double ceil(double x)
{
    long long t = (long long)x;

    if ((double)t < x) {
        t++;
    }
    return (double)t;
}

double sqrt(double x)
{
    double r;

    if (x <= 0) {
        return 0;
    }
    r = x > 1 ? x : 1;
    for (int i = 0; i < 48; i++) {
        r = 0.5 * (r + x / r);
    }
    return r;
}

double fmod(double x, double y)
{
    long long q;

    if (y == 0) {
        return 0;
    }
    q = (long long)(x / y);
    return x - (double)q * y;
}

static double sin_small(double x)
{
    double x2 = x * x;
    double term = x;
    double sum = x;

    for (int n = 1; n < 10; n++) {
        term *= -x2 / (double)((2 * n) * (2 * n + 1));
        sum += term;
    }
    return sum;
}

double sin(double x)
{
    double k;

    /* Reduce to [-pi, pi]. */
    if (x > M_PI || x < -M_PI) {
        k = floor((x + M_PI) / (2 * M_PI));
        x -= k * 2 * M_PI;
    }
    if (x > M_PI_2) {
        return sin_small(M_PI - x);
    }
    if (x < -M_PI_2) {
        return sin_small(-M_PI - x);
    }
    return sin_small(x);
}

double cos(double x)
{
    return sin(x + M_PI_2);
}

double tan(double x)
{
    double c = cos(x);

    if (c == 0) {
        return 0;
    }
    return sin(x) / c;
}

static double atan_poly(double x)
{
    double x2 = x * x;

    return x * (0.9998660 + x2 * (-0.3302995 + x2 * (0.1801410 +
               x2 * (-0.0851330 + x2 * 0.0208351))));
}

double atan(double x)
{
    double ax = x < 0 ? -x : x;
    double r;

    if (ax > 1) {
        r = M_PI_2 - atan_poly(1 / ax);
    } else {
        r = atan_poly(ax);
    }
    return x < 0 ? -r : r;
}

double atan2(double y, double x)
{
    if (x > 0) {
        return atan(y / x);
    }
    if (x < 0) {
        return y >= 0 ? atan(y / x) + M_PI : atan(y / x) - M_PI;
    }
    if (y > 0) {
        return M_PI_2;
    }
    if (y < 0) {
        return -M_PI_2;
    }
    return 0;
}

double pow(double x, double y)
{
    long long n = (long long)y;
    double r = 1;

    if ((double)n != y) {
        /* Only integer exponents are needed on Zenku. */
        return 0;
    }
    if (n < 0) {
        n = -n;
        x = 1 / x;
    }
    while (n) {
        if (n & 1) {
            r *= x;
        }
        x *= x;
        n >>= 1;
    }
    return r;
}
