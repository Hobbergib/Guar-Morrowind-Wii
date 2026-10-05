/*
 * test_pack.c - reading pack files: the name hash, lookups, reads, and
 * rejecting damaged packs. The packs are built here by hand in the format
 * tools/converter/pack.py writes (docs/formats.md).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pack.h"

static int s_failures;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        if (!(cond)) {                                    \
            s_failures++;                                 \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

#define PATH "build/test.pak"

static void put32(FILE *f, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    fwrite(b, 1, 4, f);
}

static void put64(FILE *f, uint64_t v)
{
    put32(f, (uint32_t)(v >> 32));
    put32(f, (uint32_t)v);
}

typedef struct File {
    const char *name;
    const char *data;
} File;

static int by_hash(const void *a, const void *b)
{
    uint64_t ha = pack_hash(((const File *)a)->name), hb = pack_hash(((const File *)b)->name);
    return ha < hb ? -1 : ha > hb;
}

/* Writes a pack; version and swap let tests damage it. */
static void write_pack(File *files, int count, int version, int swap)
{
    qsort(files, (size_t)count, sizeof *files, by_hash);
    if (swap) {
        File t = files[0];
        files[0] = files[1];
        files[1] = t;
    }
    FILE *f = fopen(PATH, "wb");
    uint32_t data_offset = 32 + 16 * (uint32_t)count;
    fwrite("GPAK", 1, 4, f);
    uint8_t v[4] = { 0, (uint8_t)version, 0, 0 };
    fwrite(v, 1, 4, f);
    put32(f, (uint32_t)count);
    put32(f, 32);          /* index offset */
    put32(f, data_offset); /* names offset (no names here) */
    put32(f, 0);           /* names size */
    put32(f, data_offset);
    put32(f, 0);
    uint32_t offset = data_offset;
    for (int i = 0; i < count; i++) {
        put64(f, pack_hash(files[i].name));
        put32(f, offset);
        put32(f, (uint32_t)strlen(files[i].data));
        offset += (uint32_t)strlen(files[i].data);
    }
    for (int i = 0; i < count; i++)
        fwrite(files[i].data, 1, strlen(files[i].data), f);
    fclose(f);
}

static void test_hash(void)
{
    /* Published FNV-1a values; tools/converter/tests/test_pack.py checks
     * the converter against the same ones. */
    CHECK(pack_hash("") == 0xcbf29ce484222325ull, "empty");
    CHECK(pack_hash("a") == 0xaf63dc4c8601ec8cull, "a");
    CHECK(pack_hash("foobar") == 0x85944171f73967e8ull, "foobar");
    CHECK(pack_hash("Meshes\\O\\Barrel.GMD") == pack_hash("meshes/o/barrel.gmd"), "normalized");
    CHECK(pack_hash("/meshes/x") == pack_hash("meshes/x"), "leading slash");
}

static void test_find_and_read(void)
{
    File files[] = {
        { "meshes/o/barrel.gmd", "barrel" },
        { "textures/tx_wood.gtx", "wood texels" },
        { "pack/info.txt", "Guar pack" },
    };
    write_pack(files, 3, 1, 0);
    CHECK(pack_open(PATH), "open: %s", pack_error());
    CHECK(pack_count() == 3, "count %u", pack_count());

    const PackEntry *e = pack_find("Textures\\TX_Wood.gtx");
    CHECK(e != NULL && e->size == 11, "find");
    char buf[32] = { 0 };
    CHECK(e && pack_read(e, buf) && strcmp(buf, "wood texels") == 0, "read '%s'", buf);
    memset(buf, 0, sizeof buf);
    CHECK(pack_read(pack_find("meshes/o/barrel.gmd"), buf) && strcmp(buf, "barrel") == 0, "read 2");
    CHECK(pack_find("meshes/o/none.gmd") == NULL, "missing name");
    CHECK(!pack_read(NULL, buf), "read NULL");
    pack_close();
    CHECK(!pack_is_open(), "closed");
    CHECK(pack_find("pack/info.txt") == NULL, "find after close");
}

static void test_damaged(void)
{
    File files[] = { { "a", "1" }, { "b", "2" } };
    CHECK(!pack_open("build/no-such.pak"), "missing file");

    write_pack(files, 2, 2, 0);
    CHECK(!pack_open(PATH) && strstr(pack_error(), "version"), "version: %s", pack_error());

    write_pack(files, 2, 1, 1);
    CHECK(!pack_open(PATH) && strstr(pack_error(), "bad index"), "unsorted: %s", pack_error());

    FILE *f = fopen(PATH, "wb");
    fwrite("GTEX", 1, 4, f);
    fwrite("\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 1, 28, f);
    fclose(f);
    CHECK(!pack_open(PATH) && strstr(pack_error(), "not a Guar pack"), "magic: %s", pack_error());

    /* An index that runs past the end of the file. */
    write_pack(files, 2, 1, 0);
    f = fopen(PATH, "r+b");
    fseek(f, 8, SEEK_SET);
    put32(f, 1000);
    fclose(f);
    CHECK(!pack_open(PATH) && strstr(pack_error(), "damaged"), "count: %s", pack_error());
}

int main(void)
{
    test_hash();
    test_find_and_read();
    test_damaged();
    remove(PATH);
    if (s_failures) {
        printf("%d pack test(s) failed\n", s_failures);
        return 1;
    }
    printf("all pack tests passed\n");
    return 0;
}
