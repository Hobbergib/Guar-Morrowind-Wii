/* game/journal.c: how far quests are, what's written down, the topics known
 * and what was heard; saved, and loaded into a game built again. That it does
 * what OpenMW's does is tools/dialref's to check. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "game/journal.h"

typedef struct Entry {
    const char *quest;
    int index;
    const char *id;
    bool text;
    int kind; /* 0 plain, 1 its name, 2 finished, 3 begun again */
} Entry;

/* A quests file of these, whose quests' names are their second letters. */
static size_t make_quests(uint8_t *file, const Entry *entries, int count, const char *const *ids,
                          int quests)
{
    const char *sorted[16];
    for (int i = 0; i < quests; i++)
        sorted[i] = ids[i];
    for (int i = 0; i < quests; i++)
        for (int j = i + 1; j < quests; j++)
            if (name_hash(sorted[j]) < name_hash(sorted[i])) {
                const char *other = sorted[i];
                sorted[i] = sorted[j];
                sorted[j] = other;
            }
    size_t text = 1;
    for (int i = 0; i < quests; i++)
        text += strlen(sorted[i]) + 1;
    Maker m = { file };
    memcpy(m.at, "GDLQ", 4);
    m.at += 4;
    make(&m, 1, 2);
    make(&m, (unsigned)quests, 2);
    make(&m, (unsigned)count, 4);
    make(&m, (unsigned)text, 4);
    unsigned at = 1;
    for (int i = 0; i < quests; i++) {
        int first = 0, of = 0;
        while (strcmp(entries[first].quest, sorted[i]) != 0)
            first++;
        while (first + of < count && strcmp(entries[first + of].quest, sorted[i]) == 0)
            of++;
        make(&m, name_hash(sorted[i]), 4);
        make(&m, at, 4);
        make(&m, 0, 4);
        make(&m, (unsigned)first, 2);
        make(&m, (unsigned)of, 2);
        make(&m, (unsigned)sorted[i][1], 2);
        make(&m, 0, 2);
        at += (unsigned)strlen(sorted[i]) + 1;
    }
    for (int i = 0; i < count; i++) {
        make(&m, (unsigned)entries[i].index, 4);
        make(&m, name_hash(entries[i].id), 4);
        make(&m, 0, 4);
        make(&m, entries[i].text ? 20 : 0, 2);
        make(&m, (unsigned)entries[i].kind, 1);
        make(&m, 0, 1);
    }
    make_text(&m, "");
    for (int i = 0; i < quests; i++)
        make_text(&m, sorted[i]);
    return (size_t)(m.at - file);
}

int main(void)
{
    static uint8_t file[1024], saved[4096];
    const char *const ids[] = { "aXone", "bXtwo", "cYthree" };
    const Entry entries[] = {
        { "aXone", 0, "n1", true, 1 },   { "aXone", 10, "a10", true, 0 },
        { "aXone", 20, "a20", true, 2 }, { "aXone", 20, "twice", true, 0 },
        { "bXtwo", 5, "b5", true, 3 },   { "bXtwo", 7, "b7", false, 0 },
        { "bXtwo", -1, "b-", true, 0 },  { "cYthree", 1, "c1", true, 2 },
    };
    const JournalDay day = { 3, 7, 19 };
    size_t size = make_quests(file, entries, 8, ids, 3);
    size_t need = journal_memory_size(file, size);
    void *memory = malloc(need);
    CHECK(need && !journal_init(memory, need - 1, file, size));
    CHECK(journal_quest("aXone") < 0 && !journal_learn(5)); /* nothing without memory */
    CHECK(journal_init(memory, need, file, size) && journal_quest_count() == 3);
    const int one = journal_quest("AXONE"), two = journal_quest("bxtwo"),
              three = journal_quest("cYthree");
    CHECK(one >= 0 && two >= 0 && three >= 0 && journal_quest("dNone") < 0);

    printf("a quest goes on, never back, and each entry is written once\n");
    CHECK(journal_index(one) == 0 && journal_index(-1) == 0);
    CHECK(journal_add(one, 10, day) && journal_index(one) == 10 && journal_written() == 1);
    CHECK(!journal_add(one, 10, day) && journal_written() == 1);
    CHECK(journal_add(one, 20, day) && journal_index(one) == 20 && journal_finished(one));
    CHECK(!journal_add(one, 10, day) && journal_index(one) == 20);
    printf("one that's written already, with the quest set back: it's news again\n");
    journal_set_index(one, 5);
    CHECK(journal_add(one, 10, day) && journal_index(one) == 10 && journal_written() == 2);
    printf("an index it hasn't only moves it on; one without text isn't shown\n");
    CHECK(!journal_add(one, 15, day) && journal_index(one) == 15);
    CHECK(!journal_add(one, 12, day) && journal_index(one) == 15);
    CHECK(!journal_add(two, 7, day) && journal_index(two) == 7 && journal_written() == 2);
    CHECK(!journal_add(two, -1, day) && journal_index(two) == 7);
    printf("one begun again begins all of its name again\n");
    CHECK(journal_add(three, 1, day) && journal_finished(three) && journal_finished(one));
    CHECK(journal_add(two, 5, day) && journal_index(two) == 7);
    CHECK(!journal_finished(one) && !journal_finished(two) && journal_finished(three));

    printf("topics, and what was heard\n");
    CHECK(!journal_knows(5) && journal_learn(5) && journal_knows(5) && journal_learn(5));
    CHECK(journal_learn(5 + JOURNAL_KNOWN) && journal_learn(5 + 2 * JOURNAL_KNOWN)); /* one slot */
    CHECK(journal_knows(5 + 2 * JOURNAL_KNOWN) && !journal_knows(5 + 3 * JOURNAL_KNOWN));
    CHECK(journal_known() == 3);
    const uint64_t rumors = 0x1234567800000001u, trade = 0x9abcdef000000001u;
    CHECK(journal_heard(rumors, 1, 77, "Ann") && journal_heard(rumors, 2, 78, "Bob"));
    CHECK(journal_heard(rumors, 1, 78, "Bob") && journal_heard(trade, 3, 78, "Bob"));
    CHECK(journal_heard_count() == 3); /* what someone else said already counts once */
    journal_unheard(rumors, "bob");
    CHECK(journal_heard_count() == 2 && journal_heard(rumors, 2, 77, "Ann"));
    CHECK(journal_heard_count() == 3);
    journal_unheard(rumors, "Nobody");
    CHECK(journal_heard_count() == 3);

    printf("saved, and loaded with other quests in the game\n");
    const size_t wrote = journal_write(NULL, 0);
    CHECK(wrote <= sizeof saved && journal_write(saved, wrote - 1) == 0);
    CHECK(journal_write(saved, sizeof saved) == wrote);
    journal_clear();
    CHECK(journal_index(one) == 0 && !journal_knows(5) && !journal_written());
    CHECK(!journal_read(saved, wrote - 1) && journal_read(saved, wrote));
    CHECK(journal_index(one) == 15 && journal_index(two) == 7 && journal_finished(three));
    CHECK(journal_written() == 4 && journal_known() == 3 && journal_heard_count() == 3);
    static uint8_t again[4096];
    CHECK(journal_write(again, sizeof again) == wrote && !memcmp(saved, again, wrote));
    const char *const fewer[] = { "dZnew", "aXone" };
    const Entry other[] = {
        { "dZnew", 1, "d1", true, 0 },
        { "aXone", 30, "a30", true, 0 },
        { "aXone", 10, "a10", true, 0 },
    };
    static uint8_t file2[1024];
    size = make_quests(file2, other, 3, fewer, 2);
    need = journal_memory_size(file2, size);
    void *memory2 = malloc(need);
    CHECK(journal_init(memory2, need, file2, size) && journal_read(saved, wrote));
    CHECK(journal_index(journal_quest("aXone")) == 15 &&
          journal_index(journal_quest("dZnew")) == 0);
    CHECK(journal_written() == 1 && !journal_add(journal_quest("aXone"), 10, day));

    printf("a full list refuses; a damaged file isn't read past its end\n");
    int learned = journal_known();
    for (uint64_t i = 1; i <= JOURNAL_KNOWN && journal_learn(i << 20 | 7); i++)
        learned++;
    CHECK(journal_known() == learned && learned < (int)JOURNAL_KNOWN && learned > 7000);
    for (uint32_t i = 0; i < JOURNAL_HEARD + 10; i++)
        CHECK(journal_heard(trade, 100 + i, 1, "Ann") ==
              (journal_heard_count() < (int)JOURNAL_HEARD || i < JOURNAL_HEARD - 3));
    CHECK(journal_heard_count() == (int)JOURNAL_HEARD);
    for (size_t cut = 0; cut < size; cut++) {
        uint8_t *part = malloc(cut ? cut : 1);
        memcpy(part, file2, cut);
        CHECK(!journal_memory_size(part, cut));
        free(part);
    }
    srand(1);
    for (int i = 0; i < 20000; i++) {
        uint8_t *hurt = malloc(size);
        memcpy(hurt, file2, size);
        for (int k = 0; k < 3; k++)
            hurt[(size_t)rand() % size] = (uint8_t)rand();
        const size_t room = journal_memory_size(hurt, size);
        void *own = room ? malloc(room) : NULL;
        if (own && journal_init(own, room, hurt, size)) {
            journal_add(journal_quest("aXone"), 10, day);
            journal_add(journal_quest("dZnew"), 1, day);
            journal_read(saved, wrote);
            journal_write(NULL, 0);
        }
        free(own);
        free(hurt);
    }
    free(memory);
    free(memory2);
    return check_done("journal");
}
