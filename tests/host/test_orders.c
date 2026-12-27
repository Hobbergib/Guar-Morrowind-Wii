/* world/orders.c: what a script told an actor, or how far it is with its own
 * packages, found again, saved and loaded, and refused when there's no room. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "world/orders.h"

static int s_failures;

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("%s:%d: FAIL: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                           \
        }                                                           \
    } while (0)

int main(void)
{
    static _Alignas(8) uint8_t s_memory[3 * sizeof(WorldOrder)];
    const WorldRef a = { 7, 0 }, b = { 7, 1 }, c = { 9, 0 }, d = { 10, 2 };
    CHECK(orders_memory_size(3) == sizeof s_memory);
    CHECK(!orders_init(s_memory, sizeof s_memory - 1, 3));
    CHECK(orders_init(s_memory, sizeof s_memory, 3) && orders_count() == 0);

    printf("told, and found again, its texts kept\n");
    char who[] = "player", where[] = "Balmora, Guild of Mages";
    const AiPackage follow = { .kind = AI_FOLLOW,
                               .repeats = true,
                               .hours = 24.0f,
                               .to = { 1.0f, -2.0f, AI_NOWHERE },
                               .target = who,
                               .cell = where };
    const WorldOrder *o = orders_tell(a, &follow);
    memset(who, 'x', sizeof who - 1);
    memset(where, 'x', sizeof where - 1);
    CHECK(o && orders_find(a) == o && !orders_find(b));
    CHECK(o->told && !strcmp(o->package.target, "player") && o->hours_left == 24.0f &&
          !strcmp(o->package.cell, "Balmora, Guild of Mages"));

    printf("how far it is\n");
    CHECK(orders_progress(a, false, 3, 5, 2.5f, true, 8));
    CHECK(o->told && o->hours_left == 2.5f && o->spotted && o->first == 0 && o->gone == 0);
    CHECK(o->number == 8);
    CHECK(orders_progress(b, false, 3, 5, 0.0f, false, 0)); /* with its own */
    const WorldOrder *own = orders_find(b);
    CHECK(own && !own->told && own->first == 3 && own->gone == 5 && orders_count() == 2);

    printf("told something else: that instead\n");
    const AiPackage wander = { .kind = AI_WANDER, .distance = -1, .idles = { 60, 0, 0, 1 } };
    CHECK(orders_tell(a, &wander) == o && o->package.kind == AI_WANDER && !o->spotted);
    CHECK(o->number == 0);
    CHECK(o->package.target[0] == '\0' && orders_count() == 2);
    AiPackage again = follow; /* one of an order's own texts */
    again.target = "caius cosades";
    orders_tell(b, &again);
    again = orders_find(b)->package;
    again.repeats = false;
    orders_tell(b, &again);
    CHECK(!strcmp(orders_find(b)->package.target, "caius cosades"));

    printf("a Hello setting, kept through being told something\n");
    CHECK(orders_set_hello(a, 30) && o->hello == 31 && !o->waiting);
    CHECK(orders_tell(a, &wander) == o && o->hello == 31);
    CHECK(orders_set_hello(c, -4) && orders_count() == 3);
    CHECK(orders_find(c)->hello == 1 && orders_find(c)->waiting && !orders_find(c)->told);
    CHECK(!orders_set_hello(d, 10) && !orders_find(d));

    printf("no room: refused, and nothing lost\n");
    CHECK(orders_tell(c, &follow) != NULL);
    CHECK(orders_tell(d, &follow) == NULL && !orders_progress(d, false, 1, 0, 0.0f, false, 1));
    CHECK(orders_count() == 3 && orders_tell(a, &wander) != NULL);
    CHECK(orders_progress(c, true, 0, 0, 0.0f, false, 0));
    CHECK(orders_find(c)->package.kind == AI_NONE);

    printf("saved and loaded\n");
    size_t size = orders_write(NULL, 0);
    uint8_t *buf = malloc(size);
    CHECK(size == 12 + 3 * 148 && orders_write(buf, size - 1) == 0);
    CHECK(orders_write(buf, size) == size);
    orders_clear();
    CHECK(!orders_find(a));
    CHECK(!orders_read(buf, size - 1) && orders_read(buf, size) && orders_count() == 3);
    o = orders_find(a);
    CHECK(o && o->told && o->package.kind == AI_WANDER && o->package.distance == -1 &&
          o->package.idles[0] == 60 && o->package.idles[3] == 1);
    o = orders_find(b);
    CHECK(o && !strcmp(o->package.target, "caius cosades") && o->package.to.y == -2.0f &&
          o->package.to.z == AI_NOWHERE && !o->package.repeats && o->package.hours == 24.0f);
    CHECK(orders_find(c)->told && orders_find(c)->package.kind == AI_NONE);
    CHECK(orders_find(a)->hello == 31 && orders_find(b)->hello == 0 && orders_find(c)->hello == 1);
    orders_clear();
    CHECK(orders_set_hello(d, 10) && orders_write(buf, size) == 12 + 148);
    CHECK(orders_read(buf, size) == 12 + 148); /* the rest is something else's */
    CHECK(orders_find(d)->waiting && orders_find(d)->hello == 11);
    orders_progress(d, false, 0, 0, 0.0f, false, 0);
    CHECK(!orders_find(d)->waiting && orders_find(d)->hello == 11);
    buf[0] = 'X';
    CHECK(!orders_read(buf, size) && orders_count() == 1);
    free(buf);
    printf(s_failures ? "test_orders: %d checks failed\n" : "test_orders: ok\n", s_failures);
    return s_failures != 0;
}
