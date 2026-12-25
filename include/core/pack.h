/*
 * pack.h - reading the pack file (guar.pak, docs/formats.md) that the
 * converter writes with every converted model and texture in it.
 *
 * The header and index are read once, when the pack opens; after that a
 * file is found by a binary search on the 64-bit hash of its name and read
 * with one seek. Names are paths in the data folder, case-insensitive, with
 * / or \: "meshes/o/contain_barrel_01.gmd".
 *
 * Memory: the index (16 bytes per file, about 180 KB for the whole game) is
 * taken from the heap once, when the pack opens, and kept until it closes.
 * Reads go into memory the caller provides (see core/gamedata.h).
 *
 * Plain C and stdio, with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_CORE_PACK_H
#define GUAR_CORE_PACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct PackEntry {
    uint64_t hash;
    uint32_t offset;
    uint32_t size;
} PackEntry;

/* Opens a pack by its full path ("sd:/guar/data/guar.pak"). Returns false,
 * with a reason in pack_error(), if it's missing or not a valid pack. */
bool pack_open(const char *path);
void pack_close(void);
bool pack_is_open(void);
const char *pack_error(void);

uint32_t pack_count(void);

/* The 64-bit FNV-1a hash of a name, lowercased, with \ read as /. The
 * converter (tools/converter/pack.py) uses the same. */
uint64_t pack_hash(const char *name);

/* The entry for a name, or NULL if the pack doesn't have it. */
const PackEntry *pack_find(const char *name);

/* Reads an entry's size bytes into dst; or size bytes of it, from offset on
 * (false if it hasn't that many). */
bool pack_read(const PackEntry *entry, void *dst);
bool pack_read_part(const PackEntry *entry, uint32_t offset, void *dst, uint32_t size);

#endif
