/* world/gmst.c: the game's settings, found by name and read as what's asked. */
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "world/gmst.h"

int main(void)
{
    /* Sorted by their names' hashes, as the converter writes them. */
    struct {
        const char *name;
        char type;
        unsigned value;
    } rows[] = {
        { "sGoodbye", 's', 1 },         { "iFightDistanceBase", 'i', 20 },
        { "iLess", 'i', (unsigned)-3 }, { "fDispRaceMod", 'f', 0x40A00000u }, /* 5.0 */
        { "fHalf", 'f', 0x40600000u },                                        /* 3.5 */
    };
    const int count = sizeof rows / sizeof rows[0];
    for (int i = 0; i < count; i++)
        for (int j = i + 1; j < count; j++)
            if (name_hash(rows[j].name) < name_hash(rows[i].name)) {
                const __typeof__(rows[0]) other = rows[i];
                rows[i] = rows[j];
                rows[j] = other;
            }
    static uint8_t file[256];
    Maker m = { file };
    memcpy(m.at, "GGMS", 4);
    m.at += 4;
    make(&m, 1, 2);
    make(&m, 0, 2);
    make(&m, (unsigned)count, 4);
    make(&m, 9, 4);
    for (int i = 0; i < count; i++) {
        make(&m, name_hash(rows[i].name), 4);
        make(&m, (unsigned)rows[i].type, 1);
        make(&m, 0, 3);
        make(&m, rows[i].value, 4);
    }
    make_text(&m, "");
    make_text(&m, "Farvel!");
    const size_t size = (size_t)(m.at - file);

    printf("before there are any, what's asked with it\n");
    CHECK(gmst_float("fDispRaceMod", 1.0f) == 1.0f && !strcmp(gmst_string("sGoodbye", "x"), "x"));
    CHECK(gmst_open(file, size));
    printf("found, whatever their case\n");
    CHECK(gmst_float("fDispRaceMod", 1.0f) == 5.0f && gmst_float("FDISPRACEMOD", 1.0f) == 5.0f);
    CHECK(gmst_int("iFightDistanceBase", 0) == 20 && gmst_int("iLess", 0) == -3);
    CHECK(!strcmp(gmst_string("sGoodbye", ""), "Farvel!"));
    printf("a number is one of either kind; a text is none\n");
    CHECK(gmst_float("iLess", 0.0f) == -3.0f && gmst_int("fHalf", 0) == 3);
    CHECK(gmst_int("sGoodbye", 7) == 7 && !strcmp(gmst_string("fHalf", "no"), "no"));
    CHECK(gmst_int("iNone", 9) == 9);

    printf("a damaged file isn't one\n");
    for (size_t cut = 0; cut < size; cut++)
        CHECK(!gmst_open(file, cut));
    file[size - 1] = 'x';
    CHECK(!gmst_open(file, size));
    CHECK(gmst_int("iLess", 4) == 4);
    return check_done("gmst");
}
