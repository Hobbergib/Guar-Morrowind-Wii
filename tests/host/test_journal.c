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
    const char *text;
    int kind; /* 0 plain, 1 its name, 2 finished, 3 begun again */
} Entry;

/* The first quest of this name: quests of one name have the same number. */
static unsigned namesake(const char *const *ids, int quest)
{
    int q = 0;
    while (ids[q][1] != ids[quest][1])
        q++;
    return (unsigned)q;
}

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
        text += strlen(sorted[i]) + 1 + 2;
    for (int i = 0; i < count; i++)
        text += strlen(entries[i].text) + 1;
    Maker m = { file };
    memcpy(m.at, "GDLQ", 4);
    m.at += 4;
    make(&m, 2, 2);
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
        make(&m, at + (unsigned)strlen(sorted[i]) + 1, 4);
        make(&m, (unsigned)first, 2);
        make(&m, (unsigned)of, 2);
        make(&m, namesake(sorted, i), 2);
        make(&m, 0, 2);
        at += (unsigned)strlen(sorted[i]) + 1 + 2;
    }
    for (int i = 0; i < count; i++) {
        make(&m, (unsigned)entries[i].index, 4);
        make(&m, name_hash(entries[i].id), 4);
        make(&m, at, 4);
        make(&m, (unsigned)entries[i].kind, 1);
        make(&m, 0, 3);
        at += (unsigned)strlen(entries[i].text) + 1;
    }
    make_text(&m, "");
    for (int i = 0; i < quests; i++) {
        const char name[] = { sorted[i][1], '\0' };
        make_text(&m, sorted[i]);
        make_text(&m, name);
    }
    for (int i = 0; i < count; i++)
        make_text(&m, entries[i].text);
    return (size_t)(m.at - file);
}

static const uint64_t k_ann = 0xA11CE00000000001u; /* whom the scripts run on */

int main(void)
{
    static uint8_t file[1024], saved[4096];
    const char *const ids[] = { "aXone", "bXtwo", "cYthree" };
    const Entry entries[] = {
        { "aXone", 0, "n1", "X", 1 },       { "aXone", 10, "a10", "Ten.", 0 },
        { "aXone", 20, "a20", "Done.", 2 }, { "aXone", 20, "twice", "Again.", 0 },
        { "bXtwo", 5, "b5", "Anew.", 3 },   { "bXtwo", 7, "b7", "", 0 },
        { "bXtwo", -1, "b-", "Odd.", 0 },   { "cYthree", 1, "c1", "It's over.", 2 },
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
    CHECK(journal_add(one, 10, day, k_ann) && journal_index(one) == 10 && journal_written() == 1);
    CHECK(!journal_add(one, 10, day, k_ann) && journal_written() == 1);
    CHECK(journal_add(one, 20, day, k_ann) && journal_index(one) == 20 && journal_finished(one));
    CHECK(!journal_add(one, 10, day, k_ann) && journal_index(one) == 20);
    printf("one that's written already, with the quest set back: it's news again\n");
    journal_set_index(one, 5);
    CHECK(journal_add(one, 10, day, k_ann) && journal_index(one) == 10 && journal_written() == 2);
    printf("an index it hasn't only moves it on; one without text isn't shown\n");
    CHECK(!journal_add(one, 15, day, k_ann) && journal_index(one) == 15);
    CHECK(!journal_add(one, 12, day, k_ann) && journal_index(one) == 15);
    CHECK(!journal_add(two, 7, day, k_ann) && journal_index(two) == 7 && journal_written() == 2);
    CHECK(!journal_add(two, -1, day, k_ann) && journal_index(two) == 7);
    printf("one begun again begins all of its name again\n");
    CHECK(journal_add(three, 1, day, k_ann) && journal_finished(three) && journal_finished(one));
    CHECK(journal_add(two, 5, day, k_ann) && journal_index(two) == 7);
    CHECK(!journal_finished(one) && !journal_finished(two) && journal_finished(three));

    printf("what's written down, in order, with its text, its day and whom it names\n");
    const JournalEntry first = journal_entry(0), last = journal_entry(journal_written() - 1);
    CHECK(first.quest == one && !strcmp(first.text, "Ten.") && first.who == 0xA11CE000u);
    CHECK(first.when.passed == 3 && first.when.month == 7 && first.when.day == 19);
    CHECK(last.quest == two && !strcmp(last.text, "Anew."));
    CHECK(journal_entry(-1).quest == -1 && !journal_entry(journal_written()).text[0]);
    CHECK(!strcmp(journal_name(one), "X") && !strcmp(journal_quest_id(two), "bXtwo"));
    CHECK(journal_namesakes(one, two) && !journal_namesakes(one, three));
    CHECK(journal_started(one) && !journal_started(-1) && !journal_name(-1)[0]);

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
    const JournalHeard h = journal_heard_at(1);
    CHECK(h.topic == trade >> 32 && h.line == 3 && h.who == 0 && !journal_heard_at(3).line);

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
        { "dZnew", 1, "d1", "New.", 0 },
        { "aXone", 30, "a30", "Thirty.", 0 },
        { "aXone", 10, "a10", "Ten now.", 0 },
    };
    static uint8_t file2[1024];
    size = make_quests(file2, other, 3, fewer, 2);
    need = journal_memory_size(file2, size);
    void *memory2 = malloc(need);
    CHECK(journal_init(memory2, need, file2, size));
    CHECK(journal_read(saved, sizeof saved) == wrote); /* all of it, whatever's left out */
    CHECK(journal_index(journal_quest("aXone")) == 15 &&
          journal_index(journal_quest("dZnew")) == 0);
    CHECK(journal_written() == 1 && !journal_add(journal_quest("aXone"), 10, day, k_ann));
    CHECK(!strcmp(journal_entry(0).text, "Ten now.") && journal_entry(0).who == 0xA11CE000u);

    printf("a save from before it kept whom an entry names\n");
    static uint8_t old[4096];
    const size_t entries_at = 24 + 12 * 3; /* a header, and three quests begun */
    memcpy(old, saved, entries_at);
    old[5] = 1; /* its version */
    uint8_t *to = old + entries_at;
    const uint8_t *from = saved + entries_at;
    for (int i = 0; i < 4; i++, from += 20, to += 16)
        memcpy(to, from, 16);
    memcpy(to, from, (size_t)(saved + wrote - from));
    CHECK(journal_read(old, sizeof old) == wrote - 16 && !journal_read(old, wrote - 17));
    CHECK(journal_written() == 1 && journal_entry(0).who == 0 && journal_known() == 3);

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
            journal_add(journal_quest("aXone"), 10, day, k_ann);
            journal_add(journal_quest("dZnew"), 1, day, k_ann);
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
