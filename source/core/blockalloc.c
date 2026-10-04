#include <string.h>

#include "core/blockalloc.h"

void blockalloc_init(BlockAlloc *a, uint32_t region_size, Block *storage, int capacity)
{
    a->region_size = region_size;
    a->blocks = storage;
    a->count = 0;
    a->capacity = storage ? capacity : 0;
    a->used = 0;
}

bool blockalloc_find(const BlockAlloc *a, uint32_t size, uint32_t *offset)
{
    if (size == 0 || size > a->region_size)
        return false;
    uint32_t start = 0; /* the start of the gap before block i */
    for (int i = 0; i <= a->count; i++) {
        uint32_t end = i < a->count ? a->blocks[i].offset : a->region_size;
        if (end - start >= size) {
            *offset = start;
            return true;
        }
        if (i < a->count)
            start = a->blocks[i].offset + a->blocks[i].size;
    }
    return false;
}

bool blockalloc_add(BlockAlloc *a, uint32_t offset, uint32_t size, uint16_t owner)
{
    if (a->count >= a->capacity || size == 0 || offset > a->region_size ||
        size > a->region_size - offset)
        return false;
    int i = 0; /* the first block after the new one */
    while (i < a->count && a->blocks[i].offset < offset)
        i++;
    if (i > 0 && a->blocks[i - 1].offset + a->blocks[i - 1].size > offset)
        return false;
    if (i < a->count && offset + size > a->blocks[i].offset)
        return false;
    memmove(&a->blocks[i + 1], &a->blocks[i], sizeof a->blocks[0] * (size_t)(a->count - i));
    a->blocks[i] = (Block){ offset, size, owner };
    a->count++;
    a->used += size;
    return true;
}

bool blockalloc_remove(BlockAlloc *a, uint16_t owner)
{
    for (int i = 0; i < a->count; i++) {
        if (a->blocks[i].owner != owner)
            continue;
        a->used -= a->blocks[i].size;
        memmove(&a->blocks[i], &a->blocks[i + 1], sizeof a->blocks[0] * (size_t)(a->count - i - 1));
        a->count--;
        return true;
    }
    return false;
}

uint32_t blockalloc_free(const BlockAlloc *a)
{
    return a->region_size - a->used;
}

uint32_t blockalloc_largest_gap(const BlockAlloc *a)
{
    uint32_t largest = 0, start = 0;
    for (int i = 0; i <= a->count; i++) {
        uint32_t end = i < a->count ? a->blocks[i].offset : a->region_size;
        if (end - start > largest)
            largest = end - start;
        if (i < a->count)
            start = a->blocks[i].offset + a->blocks[i].size;
    }
    return largest;
}

int blockalloc_compact(
    BlockAlloc *a, uint32_t max_bytes, bool (*can_move)(uint16_t owner, void *ctx),
    void (*move)(uint16_t owner, uint32_t from, uint32_t to, uint32_t size, void *ctx), void *ctx)
{
    int moved = 0;
    uint32_t bytes = 0;
    uint32_t cursor = 0; /* where the next block that moves goes */
    for (int i = 0; i < a->count; i++) {
        Block *b = &a->blocks[i];
        if (b->offset > cursor && can_move(b->owner, ctx)) {
            if (max_bytes && moved && bytes + b->size > max_bytes)
                break;
            move(b->owner, b->offset, cursor, b->size, ctx);
            b->offset = cursor;
            moved++;
            bytes += b->size;
        }
        cursor = b->offset + b->size;
    }
    return moved;
}
