/*
 * blockalloc.h - places blocks of memory in a region, and slides them
 * together when the free room is in pieces.
 *
 * It only does the bookkeeping: blocks are (offset, size, owner), kept in
 * address order; the caller owns the memory and moves the bytes when
 * blockalloc_compact() says to. Placement is first fit. Compacting slides
 * every block that may move toward the start of the region, keeping the
 * order, so all the free room ends up in one piece (apart from gaps in
 * front of blocks that may not move).
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_CORE_BLOCKALLOC_H
#define GUAR_CORE_BLOCKALLOC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct Block {
    uint32_t offset;
    uint32_t size;
    uint16_t owner;
} Block;

typedef struct BlockAlloc {
    uint32_t region_size;
    Block *blocks; /* address order */
    int count;
    int capacity;
    uint32_t used; /* bytes in blocks */
} BlockAlloc;

/* storage holds up to capacity blocks; the caller keeps it alive. */
void blockalloc_init(BlockAlloc *alloc, uint32_t region_size, Block *storage, int capacity);

/* The lowest offset with size bytes free, or false if no gap is big enough. */
bool blockalloc_find(const BlockAlloc *alloc, uint32_t size, uint32_t *offset);

/* Records a block (from blockalloc_find()). False if it would overlap
 * another, run past the region, or the table is full. */
bool blockalloc_add(BlockAlloc *alloc, uint32_t offset, uint32_t size, uint16_t owner);

/* Forgets the owner's block. False if it has none. */
bool blockalloc_remove(BlockAlloc *alloc, uint16_t owner);

/* Bytes not in blocks, in any number of pieces. */
uint32_t blockalloc_free(const BlockAlloc *alloc);

/* The biggest single gap. */
uint32_t blockalloc_largest_gap(const BlockAlloc *alloc);

/* Slides blocks toward offset 0, in order. A block whose owner can't move
 * (can_move() false) stays, and the ones after it close up behind it.
 * move() is called for each block that moves, before the next one: it
 * must copy size bytes from offset from to offset to (to < from; the
 * ranges may overlap, as with memmove). It moves at most max_bytes (0: no
 * limit), stopping before a block that would go past it, but one block
 * always moves, however big; so the work can be spread over several calls:
 * each picks up where the last one stopped. Returns how many blocks moved:
 * 0 when there's nothing left to do. */
int blockalloc_compact(
    BlockAlloc *alloc, uint32_t max_bytes, bool (*can_move)(uint16_t owner, void *ctx),
    void (*move)(uint16_t owner, uint32_t from, uint32_t to, uint32_t size, void *ctx), void *ctx);

#endif
