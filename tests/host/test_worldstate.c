/* Host tests for world/worldstate.c: changes found, removed, refused when
 * full, written and read back, and a random run checked against a plain
 * array. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "world/worldstate.h"

static int s_failures;

#define CHECK(cond)                                                                  \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            s_failures++;                                                            \
        }                                                                            \
    } while (0)

static void *s_memory;

static void start(uint32_t capacity)
{
    free(s_memory);
    size_t size = worldstate_memory_size(capacity);
    s_memory = malloc(size);
    CHECK(worldstate_init(s_memory, size, capacity));
}

static WorldRef ref(uint16_t file, uint32_t number)
{
    WorldRef r = { number, file };
    return r;
}

static void test_basics(void)
{
    start(100);
    CHECK(worldstate_count() == 0);
    CHECK(!worldstate_find(ref(0, 1)));
    uint32_t gen = worldstate_generation();

    CHECK(worldstate_set_flags(ref(0, 1), WS_DISABLED, true) == WS_OK);
    CHECK(worldstate_generation() != gen);
    const WorldChange *c = worldstate_find(ref(0, 1));
    CHECK(c && c->flags == WS_DISABLED);
    CHECK(!worldstate_find(ref(1, 1))); /* another file's number 1 */
    CHECK(worldstate_count() == 1);

    /* Enabling again leaves nothing to remember. */
    CHECK(worldstate_set_flags(ref(0, 1), WS_DISABLED, false) == WS_OK);
    CHECK(!worldstate_find(ref(0, 1)));
    CHECK(worldstate_count() == 0);

    /* Clearing a flag an object never had changes nothing. */
    gen = worldstate_generation();
    CHECK(worldstate_set_flags(ref(0, 9), WS_DELETED, false) == WS_OK);
    CHECK(worldstate_generation() == gen);
    CHECK(worldstate_count() == 0);

    /* Moved and disabled: both kept; unmoving keeps the disable. */
    WorldPlacement where = { { 1.0f, 2.0f, 3.0f }, { 0.1f, 0.2f, 0.3f }, 1.5f };
    CHECK(worldstate_move(ref(2, 7), &where) == WS_OK);
    CHECK(worldstate_set_flags(ref(2, 7), WS_DISABLED, true) == WS_OK);
    c = worldstate_find(ref(2, 7));
    CHECK(c && c->flags == (WS_MOVED | WS_DISABLED) && c->placement.scale == 1.5f);
    worldstate_unmove(ref(2, 7));
    c = worldstate_find(ref(2, 7));
    CHECK(c && c->flags == WS_DISABLED);
    CHECK(worldstate_set_flags(ref(2, 7), WS_DISABLED, false) == WS_OK);
    CHECK(worldstate_count() == 0);

    worldstate_set_flags(ref(0, 1), WS_DELETED, true);
    worldstate_clear();
    CHECK(worldstate_count() == 0 && !worldstate_find(ref(0, 1)));
}

static void test_full(void)
{
    start(10);
    for (uint32_t i = 0; i < 10; i++) {
        CHECK(worldstate_set_flags(ref(0, i), WS_DISABLED, true) == WS_OK);
        CHECK(worldstate_nearly_full() == (i + 1 >= 9));
    }
    /* Full: another object is refused, and nothing older is lost. */
    CHECK(worldstate_set_flags(ref(0, 100), WS_DISABLED, true) == WS_FULL);
    WorldPlacement where = { { 0 }, { 0 }, 1.0f };
    CHECK(worldstate_move(ref(0, 101), &where) == WS_FULL);
    CHECK(!worldstate_find(ref(0, 100)));
    for (uint32_t i = 0; i < 10; i++)
        CHECK(worldstate_find(ref(0, i)) != NULL);
    /* An object already there can still change. */
    CHECK(worldstate_set_flags(ref(0, 3), WS_DELETED, true) == WS_OK);
    CHECK(worldstate_move(ref(0, 4), &where) == WS_OK);
    /* Making room lets the next one in. */
    CHECK(worldstate_set_flags(ref(0, 5), WS_DISABLED, false) == WS_OK);
    CHECK(worldstate_set_flags(ref(0, 100), WS_DISABLED, true) == WS_OK);
    CHECK(worldstate_count() == 10);
}

/* What changed since a generation: each object once, or not known. */
static void test_changed_since(void)
{
    start(1000);
    WorldRef out[WORLDSTATE_RECENT];
    uint32_t gen = worldstate_generation();
    CHECK(worldstate_changed_since(0, out) == -1); /* never looked */
    CHECK(worldstate_changed_since(gen, out) == 0);
    CHECK(worldstate_changed_since(gen - 1, out) == -1); /* started since: everything */

    WorldPlacement a = { { 1, 2, 3 }, { 0, 0, 0 }, 1.0f }, b = { { 4, 5, 6 }, { 0, 0, 0 }, 1.0f };
    worldstate_move(ref(1, 7), &a);
    worldstate_set_flags(ref(1, 7), WS_INVERSE, true);
    worldstate_set_flags(ref(2, 7), WS_DISABLED, true);
    CHECK(worldstate_changed_since(gen, out) == 2);
    CHECK(out[0].file == 2 && out[1].file == 1 && out[1].number == 7);

    /* The same again isn't a change (a script's SetPos every frame). */
    uint32_t still = worldstate_generation();
    worldstate_move(ref(1, 7), &a);
    worldstate_set_flags(ref(1, 7), WS_INVERSE, true);
    CHECK(worldstate_generation() == still && worldstate_changed_since(still, out) == 0);
    worldstate_move(ref(1, 7), &b);
    CHECK(worldstate_changed_since(still, out) == 1 && out[0].file == 1);
    worldstate_unmove(ref(1, 7));
    CHECK(worldstate_changed_since(still, out) == 1);

    gen = worldstate_generation();
    for (uint32_t i = 0; i < WORLDSTATE_RECENT; i++)
        worldstate_set_flags(ref(3, i), WS_DELETED, true);
    CHECK(worldstate_changed_since(gen, out) == WORLDSTATE_RECENT);
    worldstate_set_flags(ref(3, 99), WS_DELETED, true);
    CHECK(worldstate_changed_since(gen, out) == -1); /* one more than are kept */
    gen = worldstate_generation();
    worldstate_clear();
    CHECK(worldstate_changed_since(gen, out) == -1);
}

static void test_write_read(void)
{
    start(1000);
    WorldPlacement where = { { -10.5f, 20.25f, 3.0f }, { 0.0f, 1.0f, -2.0f }, 0.75f };
    for (uint32_t i = 0; i < 500; i++)
        worldstate_set_flags(ref((uint16_t)(i % 3), i * 7u), i % 2 ? WS_DISABLED : WS_DELETED,
                             true);
    worldstate_move(ref(1, 0x00FFFFFF), &where);
    const float home[3] = { 1.5f, -2.0f, 300.0f };
    CHECK(worldstate_set_home(ref(1, 0x00FFFFFF), home) == WS_OK);
    size_t size = worldstate_write(NULL, 0);
    CHECK(size == 12 + 501 * 48);
    uint8_t *buf = malloc(size);
    CHECK(worldstate_write(buf, size - 1) == 0); /* too small */
    CHECK(worldstate_write(buf, size) == size);
    CHECK(memcmp(buf, "GWST", 4) == 0);

    worldstate_clear();
    CHECK(worldstate_read(buf, size));
    CHECK(worldstate_count() == 501);
    for (uint32_t i = 0; i < 500; i++) {
        const WorldChange *c = worldstate_find(ref((uint16_t)(i % 3), i * 7u));
        CHECK(c && c->flags == (i % 2 ? WS_DISABLED : WS_DELETED));
    }
    const WorldChange *c = worldstate_find(ref(1, 0x00FFFFFF));
    CHECK(c && c->flags == (WS_MOVED | WS_HOME) &&
          memcmp(&c->placement, &where, sizeof where) == 0 &&
          memcmp(c->home, home, sizeof home) == 0);
    /* Moving it again leaves its home; putting it back forgets it. */
    where.pos[0] = 5.0f;
    worldstate_move(ref(1, 0x00FFFFFF), &where);
    c = worldstate_find(ref(1, 0x00FFFFFF));
    CHECK(c && (c->flags & WS_HOME) && c->home[2] == 300.0f);
    uint32_t generation = worldstate_generation();
    CHECK(worldstate_set_home(ref(1, 0x00FFFFFF), home) == WS_OK &&
          worldstate_generation() == generation); /* the same home: no change */
    worldstate_unmove(ref(1, 0x00FFFFFF));
    CHECK(!worldstate_find(ref(1, 0x00FFFFFF)));

    /* Damaged or too big: refused, and the pool stays as it was. */
    CHECK(!worldstate_read(buf, size - 1));
    buf[0] = 'X';
    CHECK(!worldstate_read(buf, size));
    buf[0] = 'G';
    CHECK(buf[4] == 0 && buf[5] == 2);
    buf[5] = 1; /* version 1's actors' scales had their race's in them */
    CHECK(!worldstate_read(buf, size));
    buf[5] = 2;
    start(100); /* holds fewer than the file has */
    worldstate_set_flags(ref(9, 9), WS_DISABLED, true);
    CHECK(!worldstate_read(buf, size));
    CHECK(worldstate_count() == 1 && worldstate_find(ref(9, 9)));
    free(buf);
}

/* Random sets, clears and moves, checked against a plain array, with the
 * pool kept nearly full so runs in the index are long and removals shift
 * entries back across the end of the table. */
static void test_random(void)
{
    enum { CAP = 3000, KEYS = 4000, STEPS = 200000 };
    start(CAP);
    static uint16_t model[KEYS]; /* flags per key */
    memset(model, 0, sizeof model);
    uint32_t count = 0, refused = 0;
    srand(1234);
    for (int step = 0; step < STEPS; step++) {
        uint32_t k = (uint32_t)rand() % KEYS;
        WorldRef r = ref((uint16_t)(k % 5), k * 2654435761u >> 8);
        int op = rand() % 3;
        uint16_t flag = rand() % 2 ? WS_DISABLED : WS_DELETED;
        bool on = op != 0;
        if (on && !model[k] && count == CAP) {
            CHECK(worldstate_set_flags(r, flag, true) == WS_FULL);
            refused++;
            continue;
        }
        CHECK(worldstate_set_flags(r, flag, on) == WS_OK);
        uint16_t before = model[k];
        model[k] = on ? (uint16_t)(model[k] | flag) : (uint16_t)(model[k] & ~flag);
        count += (!before && model[k]) - (before && !model[k]);
        CHECK(worldstate_count() == count);
        if (step % 997 == 0) {
            for (uint32_t j = 0; j < KEYS; j++) {
                const WorldChange *c =
                    worldstate_find(ref((uint16_t)(j % 5), j * 2654435761u >> 8));
                CHECK(model[j] ? c && c->flags == model[j] : c == NULL);
            }
        }
    }
    printf("  random: %u objects changed at the end, %u refused when full, longest probe %u\n",
           count, refused, worldstate_longest_probe());
    CHECK(refused > 0);
    CHECK(worldstate_longest_probe() < 64);
}

static void test_capacity(void)
{
    /* The game's pool: 64,000 changes, 48 bytes each plus a 256 KB index. */
    CHECK(worldstate_memory_size(WORLDSTATE_CAPACITY) == 64000u * 48u + 131072u * 2u);
    size_t size = worldstate_memory_size(10);
    void *mem = malloc(size);
    CHECK(!worldstate_init(mem, size - 1, 10));
    CHECK(!worldstate_init(mem, size, 0));
    CHECK(!worldstate_init(mem, size, 65535));
    free(mem);
}

int main(void)
{
    test_basics();
    test_full();
    test_changed_since();
    test_write_read();
    test_random();
    test_capacity();
    free(s_memory);
    if (s_failures) {
        fprintf(stderr, "worldstate: %d checks failed\n", s_failures);
        return 1;
    }
    printf("worldstate: all tests passed\n");
    return 0;
}
