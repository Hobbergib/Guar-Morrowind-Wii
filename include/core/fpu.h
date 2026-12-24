/*
 * fpu.h - the larger, the smaller and the square root, by the Wii's own
 * instructions. The C library's (newlib's) are slow there: fmaxf and fminf
 * are calls of some 60 instructions each, sqrtf works out its answer a bit
 * at a time (300), and so does sqrt (over 600). Movement and AI ask for them
 * thousands of times a frame.
 *
 * The results are the C library's exactly (tests/host/test_fpu.c), as how
 * movement rounds is part of how it follows OpenMW: only fpu_max and fpu_min
 * mustn't be given a NaN.
 *
 * core/fpu.c also puts these in the C library's place, so that everything
 * else in the game (Bullet's contact code too) gets them by the usual names;
 * call these where every cycle counts, as they're inlined.
 */
#ifndef GUAR_CORE_FPU_H
#define GUAR_CORE_FPU_H

#include <math.h>

#ifdef GEKKO

/* fsel: the second if the first is 0 or more, else the third. */
static inline float fpu_max(float a, float b)
{
    float r;
    __asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(a - b), "f"(a), "f"(b));
    return r;
}

static inline float fpu_min(float a, float b)
{
    float r;
    __asm__("fsel %0,%1,%2,%3" : "=f"(r) : "f"(a - b), "f"(b), "f"(a));
    return r;
}

/* About 1 / sqrt(x), within 1 part in 5400 (2 to the -12.4). */
static inline double fpu_root_guess(double x)
{
    double y;
    __asm__("frsqrte %0,%1" : "=f"(y) : "f"(x));
    return y;
}

/* a * b + c and c - a * b, rounded once. */
static inline double fpu_madd(double a, double b, double c)
{
    double r;
    __asm__("fmadd %0,%1,%2,%3" : "=f"(r) : "f"(a), "f"(b), "f"(c));
    return r;
}

static inline double fpu_nmsub(double a, double b, double c)
{
    double r;
    __asm__("fnmsub %0,%1,%2,%3" : "=f"(r) : "f"(a), "f"(b), "f"(c));
    return r;
}

#else /* a PC, for the tests */

static inline float fpu_max(float a, float b)
{
    return a > b ? a : b;
}

static inline float fpu_min(float a, float b)
{
    return a < b ? a : b;
}

static inline double fpu_madd(double a, double b, double c)
{
    return fma(a, b, c);
}

static inline double fpu_nmsub(double a, double b, double c)
{
    return fma(-a, b, c);
}

#endif

/* The square root of x from a guess at 1 / sqrt(x): each round doubles the
 * digits that are right (Goldschmidt's way: g goes to the root, h to half of
 * 1 / root), and the last step, from what's left over exactly, rounds it as
 * IEEE says. For x and the guess squared well within a double's range. */
static inline double fpu_root_from(double x, double guess)
{
    double g = x * guess, h = 0.5 * guess;
    for (int i = 0; i < 2; i++) {
        double off = fpu_nmsub(g, h, 0.5);
        g = fpu_madd(g, off, g);
        h = fpu_madd(h, off, h);
    }
    return fpu_madd(fpu_nmsub(g, g, x), h, g);
}

#ifdef GEKKO

#define FPU_ROOT_LEAST 1e-280 /* what fpu_root_from takes */
#define FPU_ROOT_MOST  1e280

/* 0, infinity, NaN, less than 0, and what's too small or big: newlib's. */
double fpu_sqrt_any(double x);

static inline double fpu_sqrt(double x)
{
    if (!(x >= FPU_ROOT_LEAST && x <= FPU_ROOT_MOST))
        return fpu_sqrt_any(x);
    return fpu_root_from(x, fpu_root_guess(x));
}

/* A double's root rounded to a float is the float's: it has more than twice
 * the digits. */
static inline float fpu_sqrtf(float x)
{
    if (!(x > 0.0f && x <= 3.4028235e38f))
        return (float)fpu_sqrt_any(x);
    return (float)fpu_root_from(x, fpu_root_guess(x));
}

#else

static inline double fpu_sqrt(double x)
{
    return sqrt(x);
}

static inline float fpu_sqrtf(float x)
{
    return sqrtf(x);
}

#endif

#endif
