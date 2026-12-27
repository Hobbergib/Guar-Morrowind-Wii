/* world/relations.c: what people think of the player and whether they've
 * talked, saved and loaded, and refused when there's no room. */
#include <stdint.h>
#include <string.h>

#include "check.h"
#include "world/relations.h"

int main(void)
{
    static _Alignas(8) uint8_t memory[256], saved[128];
    const WorldRef a = { 7, 0 }, b = { 7, 1 }, c = { 9, 0 }, d = { 10, 2 };
    CHECK(!relations_init(memory, relations_memory_size(3) - 1, 3));
    CHECK(relations_init(memory, sizeof memory, 3) && relations_count() == 0);

    printf("their record's, until something changes it\n");
    CHECK(relations_disposition(a, 45) == 45 && !relations_have_talked(a) && !relations_count());
    CHECK(relations_talked(a) && relations_have_talked(a) && !relations_have_talked(b));
    CHECK(relations_disposition(a, 45) == 45);
    CHECK(relations_set_disposition(b, -20) && relations_disposition(b, 45) == -20);
    CHECK(relations_set_disposition(b, 60) && relations_disposition(b, 45) == 60);
    CHECK(relations_set_disposition(c, 100000) && relations_disposition(c, 0) == INT16_MAX);
    CHECK(relations_count() == 3);
    CHECK(!relations_talked(d) && !relations_set_disposition(d, 1) && !relations_have_talked(d));

    printf("saved and loaded\n");
    const size_t size = relations_write(NULL, 0);
    CHECK(size && relations_write(saved, size - 1) == 0 && relations_write(saved, 128) == size);
    relations_clear();
    CHECK(relations_count() == 0 && !relations_have_talked(a));
    for (size_t cut = 0; cut < size; cut++)
        CHECK(!relations_read(saved, cut));
    CHECK(relations_read(saved, sizeof saved) == size && relations_count() == 3);
    CHECK(relations_have_talked(a) && relations_disposition(a, 45) == 45);
    CHECK(relations_disposition(b, 45) == 60 && !relations_have_talked(b));
    saved[5] = 2; /* another version's */
    CHECK(!relations_read(saved, size) && relations_count() == 3);
    return check_done("relations");
}
