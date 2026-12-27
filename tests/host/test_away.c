/* Tests for world/away.c: who has left their own cell. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "world/away.h"

#define ROOM 4

static WorldRef ref(uint32_t number, uint16_t file)
{
    return (WorldRef){ number, file };
}

static void start(void)
{
    static AwayActor memory[ROOM];
    assert(!away_init(NULL, sizeof memory, ROOM));
    assert(!away_init(memory, sizeof memory - 1, ROOM));
    assert(away_init(memory, sizeof memory, ROOM));
    assert(away_count() == 0 && !away_next(NULL) && !away_find(ref(1, 0)));
}

static AwayActor *add(uint32_t number, const char *file, const char *in, int x, int y)
{
    AwayActor *a = away_add(ref(number, 3));
    assert(a && a->ref.number == number && a->ref.file == 3 && a->size == 0);
    a->size = (uint32_t)strlen(file);
    memcpy(a->file, file, a->size);
    a->home = (AwayPlace){ .x = -2, .y = -9 };
    a->at = (AwayPlace){ .inside = in != NULL, .x = (int16_t)x, .y = (int16_t)y };
    if (in)
        snprintf(a->at.name, sizeof a->at.name, "%s", in);
    return a;
}

static void test_records(void)
{
    start();
    AwayActor *one = add(1, "one", "Census Office", 0, 0);
    AwayActor *two = add(2, "two", NULL, -3, 4);
    assert(((uintptr_t)one->file & 31) == 0 && ((uintptr_t)two->file & 31) == 0);
    assert(away_count() == 2 && away_find(ref(1, 3)) == one && away_find(ref(2, 3)) == two);
    assert(!away_find(ref(1, 0))); /* the same number in another file */
    assert(away_add(ref(1, 3)) == one && one->size == 3 && away_count() == 2);
    assert(away_next(NULL) == one && away_next(one) == two && !away_next(two));

    /* A record stays where it is while others come and go. */
    away_remove(one);
    assert(away_count() == 1 && !away_find(ref(1, 3)) && away_next(NULL) == two);
    assert(two->size == 3 && memcmp(two->file, "two", 3) == 0);
    AwayActor *three = add(3, "three", NULL, 0, 0);
    assert(three == one && !three->at.inside && three->at.name[0] == '\0');

    /* Full: refused, and those there stay. */
    add(4, "", NULL, 0, 0);
    add(5, "", NULL, 0, 0);
    assert(away_count() == ROOM && !away_add(ref(6, 3)) && away_add(ref(2, 3)) == two);
    away_clear();
    assert(away_count() == 0 && !away_next(NULL) && away_add(ref(6, 3)));
}

static void test_places(void)
{
    const AwayPlace hall = { .inside = true, .name = "Hall" },
                    also = { .inside = true, .x = 5, .name = "hall" },
                    room = { .inside = true, .name = "Room" }, here = { .x = 1, .y = 2 },
                    there = { .x = 1, .y = 3 }, named = { .x = 1, .y = 2, .name = "Hall" };
    assert(away_same_place(&hall, &also) && !away_same_place(&hall, &room));
    assert(away_same_place(&here, &named) && !away_same_place(&here, &there));
    assert(!away_same_place(&hall, &named));
}

static void test_save(void)
{
    start();
    add(1, "one's part", "Census Office", 0, 0);
    away_remove(add(9, "gone", NULL, 0, 0));
    add(2, "two", NULL, -3, 4)->home = (AwayPlace){ .inside = true, .name = "Hall" };
    const size_t size = away_write(NULL, 0);
    uint8_t *buf = malloc(size + 1);
    assert(away_write(buf, size - 1) == 0 && away_write(buf, size) == size);
    /* Big-endian, whatever the machine: the count, then the first one's number. */
    assert(memcmp(buf, "GWSA\0\1\0\0\0\0\0\2\0\0\0\1\0\3", 18) == 0);

    away_clear();
    add(7, "seven", NULL, 0, 0);
    assert(away_read(buf, size + 1) == size && away_count() == 2 && !away_find(ref(7, 3)));
    const AwayActor *one = away_find(ref(1, 3)), *two = away_find(ref(2, 3));
    assert(one->size == 10 && memcmp(one->file, "one's part", 10) == 0);
    assert(one->at.inside && strcmp(one->at.name, "Census Office") == 0);
    assert(!one->home.inside && one->home.x == -2 && one->home.y == -9);
    assert(two->size == 3 && !two->at.inside && two->at.x == -3 && two->at.y == 4);
    assert(two->home.inside && strcmp(two->home.name, "Hall") == 0);

    /* Not one, cut short, or more than fit: those there stay. */
    for (size_t cut = 0; cut < size; cut++)
        assert(!away_read(buf, cut) && away_count() == 2);
    buf[0] = 'X';
    assert(!away_read(buf, size));
    buf[0] = 'G';
    buf[5] = 2;
    assert(!away_read(buf, size));
    buf[5] = 1;
    buf[11] = ROOM + 1;
    assert(!away_read(buf, size) && away_count() == 2);
    buf[11] = 2;
    buf[18] = 0xFF; /* the first's part longer than there's room for */
    assert(!away_read(buf, size) && away_count() == 2);
    free(buf);
}

int main(void)
{
    test_records();
    test_places();
    test_save();
    puts("away: ok");
    return 0;
}
