/* Tests for world/farparts.c: those scripts send somewhere by name, by their
 * reference. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "world/farparts.h"

#define PEOPLE   3
#define HEADER   12
#define ENTRY    24
#define NAMES    16 /* "" and "Census Office" (docs/formats.md, "Far parts") */
#define FILE_LEN (HEADER + ENTRY * PEOPLE + NAMES + 12)

/* Three: number 7 of files 0 and 2, and number 9 of file 0, by file first. */
static void make_file(unsigned char *file)
{
    static const struct {
        unsigned number, file, inside;
        int x, y;
        unsigned name;
        const char *part;
    } k_people[PEOPLE] = {
        { 7, 0, 0, -3, -9, 0, "abcd" },
        { 9, 0, 1, 0, 0, 1, "ef" },
        { 7, 2, 0, 20, 4, 0, "ghi" },
    };
    memset(file, 0, FILE_LEN);
    memcpy(file, "GFPT", 4);
    Maker m = { file + 4 };
    make(&m, 1, 2);
    make(&m, 0, 2);
    make(&m, PEOPLE, 4);
    unsigned at = HEADER + ENTRY * PEOPLE + NAMES;
    for (int i = 0; i < PEOPLE; i++) {
        const unsigned size = (unsigned)strlen(k_people[i].part);
        make(&m, k_people[i].number, 4);
        make(&m, k_people[i].file, 2);
        make(&m, k_people[i].inside, 2);
        make(&m, (unsigned)k_people[i].x, 2);
        make(&m, (unsigned)k_people[i].y, 2);
        make(&m, k_people[i].name, 4);
        make(&m, at, 4);
        make(&m, size, 4);
        memcpy(file + at, k_people[i].part, size);
        at += 4;
    }
    memcpy(m.at + 1, "Census Office", 13);
}

static bool fill(unsigned number, unsigned file, AwayActor *who)
{
    memset(who, 0xAA, sizeof *who);
    who->ref = (WorldRef){ number, (uint16_t)file };
    return farparts_fill(who->ref, who);
}

static void test_people(void)
{
    unsigned char file[FILE_LEN];
    AwayActor who;
    CHECK(farparts_count() == 0 && !fill(7, 0, &who)); /* before there's a file */
    make_file(file);
    CHECK(farparts_use(file, sizeof file) && farparts_count() == PEOPLE);

    CHECK(fill(7, 0, &who) && who.size == 4 && memcmp(who.file, "abcd", 4) == 0);
    CHECK(!who.home.inside && who.home.x == -3 && who.home.y == -9 && who.home.name[0] == '\0');
    CHECK(who.ref.number == 7 && who.ref.file == 0); /* the caller's */
    CHECK(away_same_place(&who.home, &who.at));

    CHECK(fill(9, 0, &who) && who.size == 2 && memcmp(who.file, "ef", 2) == 0);
    CHECK(who.home.inside && strcmp(who.home.name, "Census Office") == 0);
    CHECK(who.at.inside && strcmp(who.at.name, "Census Office") == 0);

    CHECK(fill(7, 2, &who) && who.size == 3 && memcmp(who.file, "ghi", 3) == 0);
    CHECK(who.home.x == 20 && who.home.y == 4);

    /* Not in it: before, between and after those there. */
    CHECK(!fill(1, 0, &who) && !fill(8, 0, &who) && !fill(7, 1, &who) && !fill(8, 2, &who));
}

/* Damaged files are refused, and nobody is in them; nothing outside them is
 * read (the test's built to stop at that). */
static void test_damaged(void)
{
    unsigned char good[FILE_LEN];
    make_file(good);
    CHECK(!farparts_use(NULL, 0));
    for (size_t size = 0; size < FILE_LEN; size++) {
        unsigned char *cut = malloc(size ? size : 1);
        memcpy(cut, good, size);
        /* the last part's one byte of padding isn't missed */
        CHECK(farparts_use(cut, size) == (size == FILE_LEN - 1));
        AwayActor who;
        CHECK(fill(7, 2, &who) == (size == FILE_LEN - 1));
        CHECK(farparts_use(NULL, 0) == false && farparts_count() == 0);
        free(cut);
    }
    for (size_t at = 0; at < HEADER + ENTRY * PEOPLE + NAMES; at++) {
        static const unsigned char k_damage[] = { 0x00, 0x01, 0x7F, 0x80, 0xFF };
        for (size_t k = 0; k < sizeof k_damage; k++) {
            unsigned char *bad = malloc(FILE_LEN);
            memcpy(bad, good, FILE_LEN);
            bad[at] = k_damage[k];
            AwayActor who;
            if (farparts_use(bad, FILE_LEN))
                for (unsigned file = 0; file < 3; file++)
                    for (unsigned number = 6; number < 11; number++)
                        fill(number, file, &who);
            farparts_use(NULL, 0);
            free(bad);
        }
    }
    unsigned char bad[FILE_LEN];
    memcpy(bad, good, sizeof bad);
    bad[5] = 2; /* a later version */
    CHECK(!farparts_use(bad, sizeof bad));
}

/* A part longer than a record has room for is refused, not cut. */
static void test_too_long(void)
{
    const size_t size = HEADER + ENTRY * PEOPLE + NAMES + AWAY_FILE + 4;
    unsigned char *file = calloc(1, size);
    make_file(file); /* its last part, by the end of the file */
    Maker m = { file + HEADER + ENTRY * 2 + 16 };
    make(&m, HEADER + ENTRY * PEOPLE + NAMES, 4);
    make(&m, AWAY_FILE, 4);
    CHECK(farparts_use(file, size));
    AwayActor who;
    CHECK(fill(7, 2, &who) && who.size == AWAY_FILE);
    m.at -= 4;
    make(&m, AWAY_FILE + 1, 4);
    CHECK(!farparts_use(file, size));
    free(file);
}

int main(void)
{
    test_people();
    test_damaged();
    test_too_long();
    return check_done("farparts");
}
