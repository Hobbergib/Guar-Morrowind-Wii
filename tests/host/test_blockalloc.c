/* Host test for core/blockalloc.c: placement, removal, and compaction,
 * with every block's bytes checked in a shadow region after each step. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/blockalloc.h"

#define REGION   (64 * 1024)
#define CAPACITY 256
#define OWNERS   200

static int failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            failures++;                                   \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

static unsigned char memory[REGION];
static bool pinned[OWNERS];

static unsigned char pattern(uint16_t owner, uint32_t i)
{
    return (unsigned char)(owner * 31 + i * 7);
}

static void fill(uint16_t owner, uint32_t offset, uint32_t size)
{
    for (uint32_t i = 0; i < size; i++)
        memory[offset + i] = pattern(owner, i);
}

static bool can_move(uint16_t owner, void *ctx)
{
    (void)ctx;
    return !pinned[owner];
}

static void move(uint16_t owner, uint32_t from, uint32_t to, uint32_t size, void *ctx)
{
    (void)owner;
    (void)ctx;
    memmove(memory + to, memory + from, size);
}

/* Order, bounds, no overlaps, the byte count, and every block's bytes. */
static void check(const BlockAlloc *a, const char *after)
{
    uint32_t used = 0, end = 0;
    for (int i = 0; i < a->count; i++) {
        const Block *b = &a->blocks[i];
        CHECK(b->offset >= end, "%s: block %d overlaps the one before", after, i);
        CHECK(b->offset + b->size <= REGION, "%s: block %d runs past the region", after, i);
        end = b->offset + b->size;
        used += b->size;
        for (uint32_t k = 0; k < b->size; k++)
            if (memory[b->offset + k] != pattern(b->owner, k)) {
                CHECK(0, "%s: owner %u's byte %u changed", after, b->owner, k);
                break;
            }
    }
    CHECK(used == a->used, "%s: used %u, blocks add up to %u", after, a->used, used);
}

static void test_basics(void)
{
    Block storage[8];
    BlockAlloc a;
    blockalloc_init(&a, 1024, storage, 8);
    uint32_t at = 99;
    CHECK(blockalloc_find(&a, 1024, &at) && at == 0, "the whole region fits when empty");
    CHECK(!blockalloc_find(&a, 1056, &at), "more than the region doesn't");
    CHECK(blockalloc_add(&a, 0, 256, 1) && blockalloc_add(&a, 512, 256, 2), "two blocks");
    CHECK(!blockalloc_add(&a, 128, 256, 3), "an overlap is refused");
    CHECK(!blockalloc_add(&a, 896, 256, 3), "running past the end is refused");
    CHECK(blockalloc_find(&a, 256, &at) && at == 256, "first fit: the gap between, got %u", at);
    CHECK(!blockalloc_find(&a, 288, &at), "a bigger one fits no gap (256 each)");
    CHECK(blockalloc_free(&a) == 512 && blockalloc_largest_gap(&a) == 256, "free 512 in pieces");
    CHECK(blockalloc_remove(&a, 1) && !blockalloc_remove(&a, 1), "remove once");
    CHECK(blockalloc_largest_gap(&a) == 512, "the gap at the start joins: %u",
          blockalloc_largest_gap(&a));
}

static void test_compact_with_pinned(void)
{
    memset(memory, 0, sizeof memory);
    memset(pinned, 0, sizeof pinned);
    Block storage[8];
    BlockAlloc a;
    blockalloc_init(&a, 4096, storage, 8);
    /* [gap 512][A 256][gap 256][B pinned 256][gap 512][C 512] */
    blockalloc_add(&a, 512, 256, 1);
    fill(1, 512, 256);
    blockalloc_add(&a, 1024, 256, 2);
    fill(2, 1024, 256);
    blockalloc_add(&a, 1792, 512, 3);
    fill(3, 1792, 512);
    pinned[2] = true;
    int moved = blockalloc_compact(&a, 0, can_move, move, NULL);
    CHECK(moved == 2, "A and C move, B stays: moved %d", moved);
    CHECK(a.blocks[0].offset == 0 && a.blocks[1].offset == 1024 && a.blocks[2].offset == 1280,
          "A at 0, B at 1024, C right after B: %u %u %u", a.blocks[0].offset, a.blocks[1].offset,
          a.blocks[2].offset);
    check(&a, "compact with a pinned block");
    CHECK(blockalloc_largest_gap(&a) == 4096 - 1792, "the rest is one gap");
}

static void test_random(void)
{
    memset(memory, 0, sizeof memory);
    memset(pinned, 0, sizeof pinned);
    Block storage[CAPACITY];
    BlockAlloc a;
    blockalloc_init(&a, REGION, storage, CAPACITY);
    bool live[OWNERS] = { false };
    srand(12345);
    int placed = 0, refused = 0, compactions = 0;
    for (int step = 0; step < 20000 && !failures; step++) {
        int op = rand() % 10;
        uint16_t owner = (uint16_t)(rand() % OWNERS);
        if (op < 6 && !live[owner]) {
            uint32_t size = (uint32_t)(1 + rand() % 64) * 32;
            uint32_t at;
            if (blockalloc_find(&a, size, &at)) {
                CHECK(blockalloc_add(&a, at, size, owner), "a found gap takes the block");
                fill(owner, at, size);
                live[owner] = true;
                placed++;
            } else {
                refused++;
                CHECK(blockalloc_largest_gap(&a) < size, "refused only when no gap fits");
                if (blockalloc_free(&a) >= size) {
                    for (int o = 0; o < OWNERS; o++)
                        pinned[o] = live[o] && rand() % 8 == 0;
                    /* In steps of a few blocks, as the cache does over frames. */
                    while (blockalloc_compact(&a, (uint32_t)(rand() % 4096), can_move, move, NULL) >
                           0)
                        check(&a, "a compaction step");
                    compactions++;
                    check(&a, "random compaction");
                }
            }
        } else if (op < 9 && live[owner]) {
            CHECK(blockalloc_remove(&a, owner), "a live owner has a block");
            live[owner] = false;
        }
        check(&a, "random step");
    }
    printf("  random: %d placed, %d refused, %d compactions\n", placed, refused, compactions);
    CHECK(compactions > 0, "the random run compacted at least once");
}

/* Bookkeeping only: where blocks would go, without moving bytes. */
static void move_nothing(uint16_t owner, uint32_t from, uint32_t to, uint32_t size, void *ctx)
{
    (void)owner;
    (void)from;
    (void)to;
    (void)size;
    (void)ctx;
}

/* Compacting in steps ends where compacting at once does. */
static void test_steps(void)
{
    memset(memory, 0, sizeof memory);
    memset(pinned, 0, sizeof pinned);
    Block storage[16], whole_storage[16];
    BlockAlloc a, whole;
    blockalloc_init(&a, 8192, storage, 16);
    blockalloc_init(&whole, 8192, whole_storage, 16);
    for (uint16_t i = 0; i < 12; i++) {
        uint32_t at = i * 640u, size = 128u + (i % 4) * 96u;
        blockalloc_add(&a, at, size, i);
        blockalloc_add(&whole, at, size, i);
        fill(i, at, size);
    }
    pinned[5] = true;
    blockalloc_compact(&whole, 0, can_move, move_nothing, NULL);
    int steps = 0, moved;
    while ((moved = blockalloc_compact(&a, 1, can_move, move, NULL)) > 0) {
        CHECK(moved == 1, "a budget of 1 byte moves one block per step, moved %d", moved);
        check(&a, "a one-block step");
        steps++;
    }
    CHECK(steps == 10, "every block but the first and the pinned one moved: %d steps", steps);
    for (int i = 0; i < a.count; i++)
        CHECK(a.blocks[i].offset == whole.blocks[i].offset, "block %d ends at %u, not %u", i,
              a.blocks[i].offset, whole.blocks[i].offset);
}

/* A step stays within its budget, unless one block alone is bigger. */
static void test_step_budget(void)
{
    memset(pinned, 0, sizeof pinned);
    Block storage[8];
    BlockAlloc a;
    blockalloc_init(&a, 4096, storage, 8);
    for (uint16_t i = 0; i < 4; i++) {
        blockalloc_add(&a, 200u + i * 400u, 300, i); /* a gap in front of each */
        fill(i, 200u + i * 400u, 300);
    }
    CHECK(blockalloc_compact(&a, 700, can_move, move, NULL) == 2,
          "a 700-byte step moves two 300-byte blocks, not three");
    check(&a, "a 700-byte step");
    CHECK(blockalloc_compact(&a, 100, can_move, move, NULL) == 1,
          "a step smaller than a block still moves one");
    check(&a, "a 100-byte step");
    CHECK(blockalloc_compact(&a, 0, can_move, move, NULL) == 1, "the last block moves");
    CHECK(blockalloc_compact(&a, 0, can_move, move, NULL) == 0, "then nothing is left to do");
    check(&a, "the budget test");
}

int main(void)
{
    test_basics();
    test_compact_with_pinned();
    test_steps();
    test_step_budget();
    test_random();
    if (failures)
        return 1;
    printf("blockalloc: all tests passed\n");
    return 0;
}
