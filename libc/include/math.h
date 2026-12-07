#ifndef ZENKU_MATH_H
#define ZENKU_MATH_H

#define M_PI   3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.78539816339744830962
#define HUGE_VAL (__builtin_huge_val())
#define INFINITY (__builtin_inff())

double fabs(double x);
double floor(double x);
double ceil(double x);
double sqrt(double x);
double fmod(double x, double y);
double sin(double x);
double cos(double x);
double tan(double x);
double atan(double x);
double atan2(double y, double x);
double pow(double x, double y);

float fabsf(float x);
float ceilf(float x);
float floorf(float x);
double trunc(double x);
double round(double x);
double rint(double x);
double nearbyint(double x);
long lround(double x);
double fmin(double x, double y);
double fmax(double x, double y);
double copysign(double x, double y);
double exp(double x);
double log(double x);
double log10(double x);
double hypot(double x, double y);

#endif
