#include <string.h>
#include <strings.h>

#include "game/journal.h"

#define MAGIC   "GDLQ"
#define VERSION 2
#define HEADER  16
#define QUEST   20 /* bytes in the file */
#define ENTRY   16

#define FILE_MAGIC  "GWSJ"
#define FILE_VER    2 /* 1, without whom an entry names, is read too */
#define FILE_HEADER 24
#define FILE_QUEST  12
#define FILE_ENTRY  20
#define FILE_TOPIC  8
#define FILE_HEARD  16

enum { PLAIN, NAME, FINISHED, RESTART }; /* an entry: ESM::DialInfo::QuestStatus */

typedef struct State {
    int32_t index;
    bool started, finished;
} State;

typedef struct Written { /* in the journal, in the order it was */
    uint16_t entry, quest;
    uint8_t month, day;
    int32_t passed;
    uint32_t who;
} Written;

typedef struct Heard {
    uint32_t topic, line, who, called; /* the first halves of topic's and who's hashes */
} Heard;

/* The game's. */
static const uint8_t *s_quests, *s_entries;
static const char *s_text;
static int s_quest_count, s_entry_count;
/* The player's. */
static uint64_t *s_known; /* JOURNAL_KNOWN of them, by hash; 0: free */
static Heard *s_heard;
static State *s_state;     /* per quest */
static Written *s_written; /* as many as there are entries */
static uint8_t *s_has;     /* per entry: whether it's written */
static int s_known_count, s_heard_count, s_written_count;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t be16(const uint8_t *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

/* As the converter names quests and lines (cells.py's name_hash). */
static uint32_t hash_of(const char *name)
{
    uint32_t h = 0x811c9dc5u;
    for (; *name; name++) {
        const uint8_t c = (uint8_t)*name;
        h = (h ^ (c >= 'A' && c <= 'Z' ? c + 32u : c)) * 0x01000193u;
    }
    return h;
}

static uint32_t short_of(uint64_t hash)
{
    return (uint32_t)(hash >> 32);
}

/* ---- the game's quests ---- */

static uint32_t quest_hash(int q)
{
    return be32(s_quests + q * QUEST);
}

static const char *quest_id(int q)
{
    return s_text + be32(s_quests + q * QUEST + 4);
}

static const char *quest_name(int q)
{
    return s_text + be32(s_quests + q * QUEST + 8);
}

static int first_entry(int q)
{
    return (int)be16(s_quests + q * QUEST + 12);
}

static int entries_of(int q)
{
    return (int)be16(s_quests + q * QUEST + 14);
}

/* Quests of the same name have the same number here. */
static uint32_t name_of(int q)
{
    return be16(s_quests + q * QUEST + 16);
}

static int32_t entry_index(int e)
{
    return (int32_t)be32(s_entries + e * ENTRY);
}

static uint32_t entry_id(int e)
{
    return be32(s_entries + e * ENTRY + 4);
}

static const char *entry_text(int e)
{
    return s_text + be32(s_entries + e * ENTRY + 8);
}

static int entry_kind(int e)
{
    return s_entries[e * ENTRY + 12];
}

/* Where the file's parts are, having checked that all of it is in it. */
static bool open_file(const void *quests, size_t size)
{
    const uint8_t *file = quests;
    if (!file || size < HEADER || memcmp(file, MAGIC, 4) != 0 || be16(file + 4) != VERSION)
        return false;
    const uint32_t count = be16(file + 6), entries = be32(file + 8), text = be32(file + 12);
    if (entries > 0xFFFF || !text ||
        size - HEADER < (uint64_t)count * QUEST + (uint64_t)entries * ENTRY + text)
        return false;
    s_quests = file + HEADER;
    s_entries = s_quests + count * QUEST;
    s_text = (const char *)s_entries + entries * ENTRY;
    s_quest_count = (int)count;
    s_entry_count = (int)entries;
    bool ok = s_text[text - 1] == '\0';
    for (int q = 0; ok && q < s_quest_count; q++)
        ok = be32(s_quests + q * QUEST + 4) < text && be32(s_quests + q * QUEST + 8) < text &&
             first_entry(q) + entries_of(q) <= s_entry_count &&
             (q == 0 || quest_hash(q - 1) < quest_hash(q));
    for (int e = 0; ok && e < s_entry_count; e++)
        ok = be32(s_entries + e * ENTRY + 8) < text;
    return ok;
}

int journal_quest(const char *id)
{
    const uint32_t hash = hash_of(id);
    int lo = 0, hi = s_quest_count;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (quest_hash(mid) < hash)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < s_quest_count && strcasecmp(quest_id(lo), id) == 0 ? lo : -1;
}

int journal_quest_count(void)
{
    return s_quest_count;
}

/* ---- the player's ---- */

static size_t memory_for(int quests, int entries)
{
    return JOURNAL_KNOWN * sizeof(uint64_t) + JOURNAL_HEARD * sizeof(Heard) +
           (size_t)quests * sizeof(State) + (size_t)entries * (sizeof(Written) + 1);
}

size_t journal_memory_size(const void *quests, size_t size)
{
    return open_file(quests, size) ? memory_for(s_quest_count, s_entry_count) : 0;
}

bool journal_init(void *memory, size_t size, const void *quests, size_t quests_size)
{
    s_known = NULL;
    if (!open_file(quests, quests_size)) {
        s_quest_count = s_entry_count = 0;
        return false;
    }
    if (!memory || size < memory_for(s_quest_count, s_entry_count)) {
        s_quest_count = s_entry_count = 0;
        return false;
    }
    s_known = memory;
    s_heard = (Heard *)(s_known + JOURNAL_KNOWN);
    s_state = (State *)(s_heard + JOURNAL_HEARD);
    s_written = (Written *)(s_state + s_quest_count);
    s_has = (uint8_t *)(s_written + s_entry_count);
    journal_clear();
    return true;
}

void journal_clear(void)
{
    s_known_count = s_heard_count = s_written_count = 0;
    if (!s_known)
        return;
    memset(s_known, 0, JOURNAL_KNOWN * sizeof *s_known);
    memset(s_state, 0, (size_t)s_quest_count * sizeof *s_state);
    memset(s_has, 0, (size_t)s_entry_count);
}

static bool there(int quest)
{
    return s_known && quest >= 0 && quest < s_quest_count;
}

int journal_index(int quest)
{
    return there(quest) ? s_state[quest].index : 0;
}

void journal_set_index(int quest, int index)
{
    if (!there(quest))
        return;
    s_state[quest].started = true;
    s_state[quest].index = index;
}

bool journal_finished(int quest)
{
    return there(quest) && s_state[quest].finished;
}

bool journal_started(int quest)
{
    return there(quest) && s_state[quest].started;
}

const char *journal_quest_id(int quest)
{
    return quest >= 0 && quest < s_quest_count ? quest_id(quest) : "";
}

const char *journal_name(int quest)
{
    return there(quest) ? quest_name(quest) : "";
}

bool journal_namesakes(int quest, int other)
{
    return there(quest) && there(other) && name_of(quest) == name_of(other);
}

int journal_written(void)
{
    return s_written_count;
}

JournalEntry journal_entry(int i)
{
    if (i < 0 || i >= s_written_count)
        return (JournalEntry){ .quest = -1, .text = "" };
    const Written *w = &s_written[i];
    return (JournalEntry){ .quest = w->quest,
                           .text = entry_text(w->entry),
                           .when = { w->passed, w->month, w->day },
                           .who = w->who };
}

static void write_down(int quest, int entry, JournalDay when, uint32_t who)
{
    s_has[entry] = 1;
    s_written[s_written_count++] = (Written){ .entry = (uint16_t)entry,
                                              .quest = (uint16_t)quest,
                                              .month = (uint8_t)when.month,
                                              .day = (uint8_t)when.day,
                                              .passed = when.passed,
                                              .who = who };
}

/* Quest::addEntry; a quest begun again begins all of its name again. */
static void go_on(int quest, int entry)
{
    State *s = &s_state[quest];
    const int kind = entry_kind(entry);
    if (kind == FINISHED || kind == RESTART)
        s->finished = kind == FINISHED;
    if (entry_index(entry) > s->index)
        s->index = entry_index(entry);
    for (int q = 0; kind == RESTART && q < s_quest_count; q++)
        if (name_of(q) == name_of(quest))
            s_state[q].finished = false;
}

/* Journal::addEntry, and OpJournal's way with an index the quest hasn't. */
bool journal_add(int quest, int index, JournalDay when, uint64_t who)
{
    if (!there(quest))
        return false;
    int entry = first_entry(quest);
    const int end = entry + entries_of(quest);
    while (entry < end && entry_index(entry) != index)
        entry++; /* the first with this index */
    const bool further = s_state[quest].index < index;
    if (entry == end || s_has[entry]) {
        if (further)
            journal_set_index(quest, index);
        return further && entry < end;
    }
    s_state[quest].started = true;
    if (index == -1) /* an entry without an index, to OpenMW: an error it swallows */
        return false;
    go_on(quest, entry);
    if (!entry_text(entry)[0])
        return false;
    write_down(quest, entry, when, short_of(who));
    return true;
}

static uint32_t slot_of(uint64_t topic)
{
    uint32_t i = (uint32_t)topic & (JOURNAL_KNOWN - 1);
    while (s_known[i] && s_known[i] != topic)
        i = (i + 1) & (JOURNAL_KNOWN - 1);
    return i;
}

bool journal_knows(uint64_t topic)
{
    return s_known && s_known[slot_of(topic)] == topic;
}

bool journal_learn(uint64_t topic)
{
    if (!s_known)
        return false;
    const uint32_t i = slot_of(topic);
    if (s_known[i] == topic)
        return true;
    if (s_known_count >= (int)(JOURNAL_KNOWN / 8 * 7)) /* fuller, looking for one takes long */
        return false;
    s_known[i] = topic;
    s_known_count++;
    return true;
}

int journal_known(void)
{
    return s_known_count;
}

/* Journal::addTopic. */
bool journal_heard(uint64_t topic, uint32_t line, uint64_t who, const char *called)
{
    if (!s_known)
        return false;
    for (int i = 0; i < s_heard_count; i++)
        if (s_heard[i].topic == short_of(topic) && s_heard[i].line == line)
            return true;
    if (s_heard_count >= (int)JOURNAL_HEARD)
        return false;
    s_heard[s_heard_count++] = (Heard){ short_of(topic), line, short_of(who), hash_of(called) };
    return true;
}

/* Journal::removeLastAddedTopicResponse. */
void journal_unheard(uint64_t topic, const char *called)
{
    const uint32_t name = hash_of(called);
    for (int i = s_heard_count - 1; i >= 0; i--) {
        if (s_heard[i].topic != short_of(topic) || s_heard[i].called != name)
            continue;
        s_heard_count--;
        memmove(&s_heard[i], &s_heard[i + 1], (size_t)(s_heard_count - i) * sizeof *s_heard);
        return;
    }
}

int journal_heard_count(void)
{
    return s_heard_count;
}

JournalHeard journal_heard_at(int i)
{
    if (i < 0 || i >= s_heard_count)
        return (JournalHeard){ 0, 0, 0 };
    return (JournalHeard){ s_heard[i].topic, s_heard[i].line, s_heard[i].who };
}

/* ---- saved ---- */

static uint8_t *put(uint8_t *p, uint32_t v, int bytes)
{
    for (int i = bytes - 1; i >= 0; i--)
        *p++ = (uint8_t)(v >> (8 * i));
    return p;
}

static uint32_t get(const uint8_t **p, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++)
        v = v << 8 | *(*p)++;
    return v;
}

size_t journal_write(void *buf, size_t size)
{
    uint32_t started = 0;
    for (int q = 0; s_known && q < s_quest_count; q++)
        started += s_state[q].started;
    const size_t need = FILE_HEADER + (size_t)started * FILE_QUEST +
                        (size_t)s_written_count * FILE_ENTRY + (size_t)s_known_count * FILE_TOPIC +
                        (size_t)s_heard_count * FILE_HEARD;
    if (!buf)
        return need;
    if (size < need)
        return 0;
    uint8_t *p = buf;
    memcpy(p, FILE_MAGIC, 4);
    p = put(p + 4, FILE_VER, 2);
    p = put(p, 0, 2);
    p = put(p, started, 4);
    p = put(p, (uint32_t)s_written_count, 4);
    p = put(p, (uint32_t)s_known_count, 4);
    p = put(p, (uint32_t)s_heard_count, 4);
    for (int q = 0; started && q < s_quest_count; q++) {
        if (!s_state[q].started)
            continue;
        p = put(p, quest_hash(q), 4);
        p = put(p, (uint32_t)s_state[q].index, 4);
        p = put(p, s_state[q].finished, 4);
    }
    for (int i = 0; i < s_written_count; i++) {
        const Written *w = &s_written[i];
        p = put(p, quest_hash(w->quest), 4);
        p = put(p, entry_id(w->entry), 4);
        p = put(p, (uint32_t)w->passed, 4);
        p = put(p, w->month, 1);
        p = put(p, w->day, 1);
        p = put(p, 0, 2);
        p = put(p, w->who, 4);
    }
    for (uint32_t i = 0; s_known_count && i < JOURNAL_KNOWN; i++) {
        if (!s_known[i])
            continue;
        p = put(p, (uint32_t)(s_known[i] >> 32), 4);
        p = put(p, (uint32_t)s_known[i], 4);
    }
    for (int i = 0; i < s_heard_count; i++) {
        p = put(p, s_heard[i].topic, 4);
        p = put(p, s_heard[i].line, 4);
        p = put(p, s_heard[i].who, 4);
        p = put(p, s_heard[i].called, 4);
    }
    return need;
}

static int quest_by_hash(uint32_t hash)
{
    for (int q = 0; q < s_quest_count; q++)
        if (quest_hash(q) == hash)
            return q;
    return -1;
}

size_t journal_read(const void *buf, size_t size)
{
    const uint8_t *p = buf;
    if (!s_known || !p || size < FILE_HEADER || memcmp(p, FILE_MAGIC, 4) != 0)
        return 0;
    p += 4;
    const uint32_t version = get(&p, 2);
    if (version != 1 && version != FILE_VER)
        return 0;
    const uint32_t entry_size = version == 1 ? FILE_ENTRY - 4 : FILE_ENTRY;
    p += 2;
    const uint32_t started = get(&p, 4), written = get(&p, 4), known = get(&p, 4),
                   heard = get(&p, 4);
    if (known > JOURNAL_KNOWN || heard > JOURNAL_HEARD || started > size || written > size ||
        size - FILE_HEADER < (uint64_t)started * FILE_QUEST + (uint64_t)written * entry_size +
                                 (uint64_t)known * FILE_TOPIC + (uint64_t)heard * FILE_HEARD)
        return 0;
    journal_clear();
    for (uint32_t i = 0; i < started; i++) {
        const int q = quest_by_hash(get(&p, 4));
        const int32_t index = (int32_t)get(&p, 4);
        const bool finished = get(&p, 4) != 0;
        if (q >= 0)
            s_state[q] = (State){ index, true, finished };
    }
    for (uint32_t i = 0; i < written; i++) {
        const int q = quest_by_hash(get(&p, 4));
        const uint32_t id = get(&p, 4);
        JournalDay when = { .passed = (int32_t)get(&p, 4) };
        when.month = (int)get(&p, 1);
        when.day = (int)get(&p, 1);
        p += 2;
        const uint32_t who = version == 1 ? 0 : get(&p, 4);
        for (int e = q < 0 ? 0 : first_entry(q); q >= 0 && e < first_entry(q) + entries_of(q);
             e++) {
            if (entry_id(e) != id || s_has[e])
                continue;
            write_down(q, e, when, who);
            break;
        }
    }
    for (uint32_t i = 0; i < known; i++) {
        const uint64_t high = get(&p, 4);
        journal_learn(high << 32 | get(&p, 4));
    }
    for (uint32_t i = 0; i < heard; i++) {
        Heard *h = &s_heard[s_heard_count++];
        h->topic = get(&p, 4);
        h->line = get(&p, 4);
        h->who = get(&p, 4);
        h->called = get(&p, 4);
    }
    return (size_t)(p - (const uint8_t *)buf);
}
