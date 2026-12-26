#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pack.h"

#define HEADER_SIZE 32
#define ENTRY_SIZE  16
#define PAK_VERSION 1

static FILE *s_file;
static PackEntry *s_entries;
static uint32_t s_count;
static long s_file_size;
static const char *s_error = "no pack open";

/* The file is big-endian; read it byte by byte so this also works on a PC. */
static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}

static bool fail(const char *why)
{
    s_error = why;
    pack_close();
    return false;
}

bool pack_open(const char *path)
{
    pack_close();
    s_file = fopen(path, "rb");
    if (!s_file)
        return fail("not found");

    uint8_t header[HEADER_SIZE];
    if (fread(header, 1, HEADER_SIZE, s_file) != HEADER_SIZE || memcmp(header, "GPAK", 4) != 0)
        return fail("not a Guar pack");
    if (((header[4] << 8) | header[5]) != PAK_VERSION)
        return fail("made by another converter version: build it again");
    uint32_t count = be32(header + 8);
    uint32_t index_offset = be32(header + 12);

    if (fseek(s_file, 0, SEEK_END) != 0)
        return fail("can't read it");
    s_file_size = ftell(s_file);
    if (s_file_size < HEADER_SIZE || count == 0 ||
        (uint64_t)index_offset + (uint64_t)count * ENTRY_SIZE > (uint64_t)s_file_size)
        return fail("damaged (the index doesn't fit in the file)");

    uint8_t *raw = malloc((size_t)count * ENTRY_SIZE);
    s_entries = malloc((size_t)count * sizeof *s_entries);
    if (!raw || !s_entries) {
        free(raw);
        return fail("no memory for the index");
    }
    bool ok = fseek(s_file, (long)index_offset, SEEK_SET) == 0 &&
              fread(raw, 1, (size_t)count * ENTRY_SIZE, s_file) == (size_t)count * ENTRY_SIZE;
    for (uint32_t i = 0; ok && i < count; i++) {
        const uint8_t *e = raw + (size_t)i * ENTRY_SIZE;
        s_entries[i].hash = be64(e);
        s_entries[i].offset = be32(e + 8);
        s_entries[i].size = be32(e + 12);
        ok = s_entries[i].offset <= (uint32_t)s_file_size &&
             s_entries[i].size <= (uint32_t)s_file_size - s_entries[i].offset &&
             (i == 0 || s_entries[i - 1].hash < s_entries[i].hash);
    }
    free(raw);
    if (!ok)
        return fail("damaged (bad index)");
    s_count = count;
    s_error = NULL;
    return true;
}

void pack_close(void)
{
    if (s_file)
        fclose(s_file);
    free(s_entries);
    s_file = NULL;
    s_entries = NULL;
    s_count = 0;
}

bool pack_is_open(void)
{
    return s_file != NULL;
}

const char *pack_error(void)
{
    return s_error ? s_error : "no error";
}

uint32_t pack_count(void)
{
    return s_count;
}

uint64_t pack_hash(const char *name)
{
    uint64_t h = 0xcbf29ce484222325ull;
    while (*name == '/' || *name == '\\')
        name++; /* names are relative: a leading slash means nothing */
    for (const char *p = name; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '\\')
            c = '/';
        else if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c - 'A' + 'a');
        h ^= c;
        h *= 0x100000001b3ull;
    }
    return h;
}

const PackEntry *pack_find(const char *name)
{
    uint64_t h = pack_hash(name);
    uint32_t lo = 0, hi = s_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (s_entries[mid].hash < h)
            lo = mid + 1;
        else
            hi = mid;
    }
    return (lo < s_count && s_entries[lo].hash == h) ? &s_entries[lo] : NULL;
}

bool pack_read_part(const PackEntry *entry, uint32_t offset, void *dst, uint32_t size)
{
    if (!s_file || !entry || offset > entry->size || size > entry->size - offset)
        return false;
    return fseek(s_file, (long)(entry->offset + offset), SEEK_SET) == 0 &&
           fread(dst, 1, size, s_file) == size;
}

bool pack_read(const PackEntry *entry, void *dst)
{
    return entry && pack_read_part(entry, 0, dst, entry->size);
}
