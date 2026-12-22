/*
 * test_scriptstage.c - the scripts a cell's loader reads with it
 * (script/scriptstage.h): repeats out in any case, the rest in pack order
 * with the missing ones last, and found again by ID.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "script/scriptstage.h"

static int s_failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            s_failures++;                                 \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

/* Any hash that ignores case does (the game's is scriptlocals_hash). */
static uint32_t hash_of(const char *name)
{
    uint32_t h = 2166136261u;
    for (; *name; name++)
        h = (h ^ (uint32_t)tolower((unsigned char)*name)) * 16777619u;
    return h;
}

static StagedScript entry(const char *name, uint32_t size, uint32_t position)
{
    return (StagedScript){ name, hash_of(name), size, position, NULL };
}

static void test_plan(void)
{
    StagedScript s[] = {
        entry("SignRotate", 300, 5000),       entry("Sound_Water_Spout", 200, 100),
        entry("signrotate", 300, 5000),       entry("NoSuchScript", 0, 0),
        entry("SIGNROTATE", 300, 5000),       entry("OutsideBanner", 150, 2500),
        entry("Sound_Water_Spout", 200, 100),
    };
    uint32_t n = scriptstage_plan(s, sizeof s / sizeof s[0]);
    CHECK(n == 4, "each script once, whatever its case (%u)", n);
    CHECK(n == 4 && s[0].position == 100 && s[1].position == 2500 && s[2].position == 5000,
          "in pack order: %u %u %u", s[0].position, s[1].position, s[2].position);
    CHECK(n == 4 && s[3].size == 0 && strcmp(s[3].name, "NoSuchScript") == 0,
          "the one the pack doesn't have last: %s", s[3].name);
    CHECK(scriptstage_plan(s, 0) == 0, "nothing to plan");
    StagedScript one = entry("Only", 10, 7);
    CHECK(scriptstage_plan(&one, 1) == 1 && one.position == 7, "one stays");
}

static void test_find(void)
{
    static const char file_a[] = "compiled A", file_b[] = "compiled B";
    StagedScript s[] = { entry("Sound_Water_Spout", sizeof file_a, 100),
                         entry("SignRotate", sizeof file_b, 5000), entry("NotRead", 40, 9000) };
    s[0].file = file_a;
    s[1].file = file_b; /* NotRead: no room left in the slot */
    uint32_t size = 0;
    const void *f = scriptstage_find(s, 3, "signrotate", hash_of("signrotate"), &size);
    CHECK(f == file_b && size == sizeof file_b, "found in any case, with its size");
    f = scriptstage_find(s, 3, "Sound_Water_Spout", hash_of("Sound_Water_Spout"), &size);
    CHECK(f == file_a && size == sizeof file_a, "and the other");
    CHECK(scriptstage_find(s, 3, "NotRead", hash_of("NotRead"), &size) == NULL,
          "one that wasn't read isn't found");
    CHECK(scriptstage_find(s, 3, "Elsewhere", hash_of("Elsewhere"), &size) == NULL,
          "nor one the cell doesn't run");
    CHECK(scriptstage_find(s, 3, "SignRotat", hash_of("SignRotate"), &size) == NULL,
          "the same hash isn't enough: the name must match");
    CHECK(scriptstage_find(NULL, 0, "SignRotate", hash_of("SignRotate"), &size) == NULL,
          "a slot with none");
}

int main(void)
{
    test_plan();
    test_find();
    if (s_failures) {
        printf("%d check(s) failed\n", s_failures);
        return EXIT_FAILURE;
    }
    printf("scriptstage: all tests passed\n");
    return EXIT_SUCCESS;
}
