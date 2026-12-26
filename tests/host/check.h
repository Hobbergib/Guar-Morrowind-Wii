/* check.h - for the tests here: CHECK says what doesn't hold, and goes on. */
#ifndef GUAR_TESTS_CHECK_H
#define GUAR_TESTS_CHECK_H

#include <stdio.h>

static int s_failures;

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                           \
        }                                                           \
    } while (0)

/* A test's last line: what main returns. */
static int check_done(const char *name)
{
    if (s_failures)
        printf("%s: %d failed\n", name, s_failures);
    else
        printf("%s: ok\n", name);
    return s_failures ? 1 : 0;
}

/* Big-endian numbers for made-up files, as the Wii has them. */
typedef struct Maker {
    unsigned char *at;
} Maker;

static inline void make(Maker *m, unsigned v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        *m->at++ = (unsigned char)(v >> (8 * i));
}

static inline void make_text(Maker *m, const char *text)
{
    do
        *m->at++ = (unsigned char)*text;
    while (*text++);
}

/* Names' hashes in the files (cells.py's name_hash). */
static inline unsigned name_hash(const char *name)
{
    unsigned h = 0x811c9dc5u;
    for (; *name; name++)
        h = (h ^ (unsigned char)(*name >= 'A' && *name <= 'Z' ? *name + 32 : *name)) * 0x01000193u;
    return h;
}

#endif
