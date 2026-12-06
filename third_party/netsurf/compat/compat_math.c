/*
 * Zenku port of NetSurf: a tiny libm.
 *
 * Only a handful of double-precision routines are used by NetSurf's core
 * (fabs, ceil, sin, cos); the rest are provided so the declared prototypes
 * resolve and to keep the layout/redraw code honest.
 */

#include <math.h>

#define PI 3.14159265358979323846
#define TWOPI 6.28318530717958647692
#define LN2 0.69314718055994530942

double fabs(double x)
{
    return __builtin_fabs(x);
}

float fabsf(float x)
{
    return __builtin_fabsf(x);
}

float ceilf(float x)
{
    return (float)ceil((double)x);
}

float floorf(float x)
{
    return (float)floor((double)x);
}

double ceil(double x)
{
    long long i = (long long)x;

    if ((double)i < x) {
        i++;
    }
    return (double)i;
}

double floor(double x)
{
    long long i = (long long)x;

    if ((double)i > x) {
        i--;
    }
    return (double)i;
}

double trunc(double x)
{
    return (double)(long long)x;
}

double round(double x)
{
    return x >= 0 ? floor(x + 0.5) : ceil(x - 0.5);
}

double rint(double x)
{
    return round(x);
}

double nearbyint(double x)
{
    return round(x);
}

long lround(double x)
{
    return (long)round(x);
}

double fmod(double x, double y)
{
    if (y == 0) {
        return 0;
    }
    return x - trunc(x / y) * y;
}

double fmin(double x, double y)
{
    return x < y ? x : y;
}

double fmax(double x, double y)
{
    return x > y ? x : y;
}

double copysign(double x, double y)
{
    return y < 0 ? -fabs(x) : fabs(x);
}

double sqrt(double x)
{
    double g;

    if (x <= 0) {
        return x == 0 ? 0 : 0;
    }
    g = x;
    for (int i = 0; i < 60; i++) {
        double ng = 0.5 * (g + x / g);

        if (ng == g) {
            break;
        }
        g = ng;
    }
    return g;
}

double exp(double x)
{
    int k;
    double r, term, sum;

    if (x > 709.0) {
        return __builtin_huge_val();
    }
    if (x < -745.0) {
        return 0;
    }
    k = (int)(x / LN2 + (x >= 0 ? 0.5 : -0.5));
    r = x - k * LN2;
    term = 1;
    sum = 1;
    for (int i = 1; i < 30; i++) {
        term *= r / i;
        sum += term;
    }
    while (k > 0) {
        sum *= 2;
        k--;
    }
    while (k < 0) {
        sum *= 0.5;
        k++;
    }
    return sum;
}

double log(double x)
{
    int k = 0;
    double z, term, sum;

    if (x <= 0) {
        return -__builtin_huge_val();
    }
    while (x > 1.5) {
        x *= 0.5;
        k++;
    }
    while (x < 0.75) {
        x *= 2;
        k--;
    }
    z = x - 1;
    term = z;
    sum = 0;
    for (int i = 1; i < 40; i++) {
        sum += ((i % 2) ? 1.0 : -1.0) * term / i;
        term *= z;
    }
    return sum + k * LN2;
}

double log10(double x)
{
    return log(x) / 2.30258509299404568402;
}

double pow(double x, double y)
{
    if (x <= 0) {
        return 0;
    }
    return exp(y * log(x));
}

double sin(double x)
{
    double term, sum, x2;

    x = x - TWOPI * floor(x / TWOPI + 0.5);
    term = x;
    sum = x;
    x2 = x * x;
    for (int i = 1; i < 20; i++) {
        term *= -x2 / ((2.0 * i) * (2.0 * i + 1.0));
        sum += term;
    }
    return sum;
}

double cos(double x)
{
    return sin(x + PI / 2);
}

double tan(double x)
{
    double c = cos(x);

    return c == 0 ? 0 : sin(x) / c;
}

double atan2(double y, double x)
{
    double r;
    int adj = 0;

    if (x > 0) {
        r = y / x;
    } else if (x < 0) {
        r = y / x;
        adj = y >= 0 ? 1 : -1;
    } else {
        if (y > 0) {
            return PI / 2;
        }
        if (y < 0) {
            return -PI / 2;
        }
        return 0;
    }
    {
        double term = r, sum = r, r2 = r * r;
        for (int i = 1; i < 30; i++) {
            term *= -r2;
            sum += term / (2.0 * i + 1.0);
        }
        if (x < 0) {
            sum += adj * PI;
        }
        return sum;
    }
}

double hypot(double x, double y)
{
    return sqrt(x * x + y * y);
}
