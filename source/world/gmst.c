#include <stdint.h>
#include <string.h>

#include "world/gmst.h"

#define MAGIC   "GGMS"
#define VERSION 1
#define HEADER  16
#define ENTRY   12

static const uint8_t *s_entries;
static const char *s_text;
static uint32_t s_count, s_text_size;

/* The file is big-endian; read a byte at a time, so a PC can too. */
static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* As the converter names them (cells.py's name_hash: FNV-1a, lower case). */
static uint32_t hash_of(const char *name)
{
    uint32_t h = 0x811c9dc5u;
    for (; *name; name++) {
        const uint8_t c = (uint8_t)*name;
        h = (h ^ (c >= 'A' && c <= 'Z' ? c + 32u : c)) * 0x01000193u;
    }
    return h;
}

bool gmst_open(const void *memory, size_t size)
{
    const uint8_t *file = memory;
    s_count = 0;
    if (!file || size < HEADER || memcmp(file, MAGIC, 4) != 0 || file[4] != 0 || file[5] != VERSION)
        return false;
    const uint32_t count = be32(file + 8), text = be32(file + 12);
    if (count > (size - HEADER) / ENTRY || text > size - HEADER - count * ENTRY || !text)
        return false;
    s_entries = file + HEADER;
    s_text = (const char *)s_entries + count * ENTRY;
    s_text_size = text;
    if (s_text[text - 1] != '\0')
        return false;
    s_count = count;
    return true;
}

static const uint8_t *find(const char *name)
{
    const uint32_t hash = hash_of(name);
    uint32_t lo = 0, hi = s_count;
    while (lo < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (be32(s_entries + mid * ENTRY) < hash)
            lo = mid + 1;
        else
            hi = mid;
    }
    const uint8_t *e = s_entries + lo * ENTRY;
    return lo < s_count && be32(e) == hash ? e : NULL;
}

/* A number, whichever kind the record has: OpenMW's ESM::Variant gives an
 * integer as a float and the other way round. */
static bool number(const char *name, float *out)
{
    const uint8_t *e = find(name);
    if (!e || (e[4] != 'i' && e[4] != 'f'))
        return false;
    const uint32_t bits = be32(e + 8);
    if (e[4] == 'i')
        *out = (float)(int32_t)bits;
    else
        memcpy(out, &bits, sizeof *out);
    return true;
}

float gmst_float(const char *name, float otherwise)
{
    float value;
    return number(name, &value) ? value : otherwise;
}

int gmst_int(const char *name, int otherwise)
{
    const uint8_t *e = find(name);
    if (e && e[4] == 'i')
        return (int32_t)be32(e + 8);
    float value;
    return number(name, &value) ? (int)value : otherwise;
}

const char *gmst_string(const char *name, const char *otherwise)
{
    const uint8_t *e = find(name);
    const uint32_t at = e && e[4] == 's' ? be32(e + 8) : s_text_size;
    return at < s_text_size ? s_text + at : otherwise;
}
