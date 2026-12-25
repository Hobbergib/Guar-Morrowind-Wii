/* The C library's fmaxf, fminf, fmax, fmin, sqrtf and sqrt by the Wii's own
 * instructions (core/fpu.h says why). The linker takes these for all of the
 * game, Bullet and libogc included, and leaves newlib's out. */
#include "core/fpu.h"

/* newlib's, a bit at a time, and right for everything. */
extern double __ieee754_sqrt(double x);

double fpu_sqrt_any(double x)
{
    return __ieee754_sqrt(x);
}

double sqrt(double x)
{
    return fpu_sqrt(x);
}

float sqrtf(float x)
{
    return fpu_sqrtf(x);
}

/* As the C library's say: of a number and a NaN, the number. */
float fmaxf(float a, float b)
{
    if (a > b || b != b)
        return a;
    return b;
}

float fminf(float a, float b)
{
    if (a < b || b != b)
        return a;
    return b;
}

double fmax(double a, double b)
{
    if (a > b || b != b)
        return a;
    return b;
}

double fmin(double a, double b)
{
    if (a < b || b != b)
        return a;
    return b;
}
