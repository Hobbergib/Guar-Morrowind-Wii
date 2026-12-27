#include <string.h>

#include "game/dialoguefile.h"

#define VERSION 1

/* dialogue/common.gdl's parts, in the order its header lists them. */
enum { NAMES, TOPICS, LINES, CONDITIONS, FACTIONS, REACTIONS, SPEAKERS, TEXT, SECTIONS };

typedef struct Section {
    uint32_t offset, count;
} Section;

typedef struct Header {
    char magic[4];
    uint16_t version, reserved;
    Section sections[SECTIONS];
} Header;

_Static_assert(sizeof(Header) == 72, "Header");
_Static_assert(sizeof(DialogueTopic) == 12, "DialogueTopic");
_Static_assert(sizeof(DialogueLine) == 32, "DialogueLine");
_Static_assert(sizeof(DialogueCondition) == 8, "DialogueCondition");
_Static_assert(sizeof(DialogueFaction) == 120, "DialogueFaction");
_Static_assert(sizeof(FactionReaction) == 4, "FactionReaction");
_Static_assert(sizeof(SpeakerIndex) == 16, "SpeakerIndex");
_Static_assert(sizeof(SpeakerRecord) == 88, "SpeakerRecord");

static const size_t k_sizes[SECTIONS] = {
    [NAMES] = sizeof(uint32_t),           [TOPICS] = sizeof(DialogueTopic),
    [LINES] = sizeof(DialogueLine),       [CONDITIONS] = sizeof(DialogueCondition),
    [FACTIONS] = sizeof(DialogueFaction), [REACTIONS] = sizeof(FactionReaction),
    [SPEAKERS] = sizeof(SpeakerIndex),    [TEXT] = 1,
};

/* ---- the files' big-endian numbers, on a PC ---------------------------- */

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define TURN16(x) ((x) = (__typeof__(x))__builtin_bswap16((uint16_t)(x)))
#define TURN32(x) ((x) = (__typeof__(x))__builtin_bswap32((uint32_t)(x)))
#define TURN64(x) ((x) = __builtin_bswap64(x))
#else
#define TURN16(x) ((void)(x))
#define TURN32(x) ((void)(x))
#define TURN64(x) ((void)(x))
#endif

static void turn_lines(DialogueLine *lines, uint32_t count, DialogueCondition *conditions,
                       uint32_t condition_count)
{
    for (uint32_t i = 0; i < count; i++) {
        DialogueLine *l = &lines[i];
        TURN16(l->topic);
        TURN16(l->order);
        TURN16(l->race);
        TURN16(l->cls);
        TURN16(l->faction);
        TURN16(l->player_faction);
        TURN16(l->cell);
        TURN16(l->first_condition);
        TURN16(l->disposition);
        TURN16(l->answer_size);
        TURN32(l->answer);
        TURN32(l->id);
    }
    for (uint32_t i = 0; i < condition_count; i++) {
        TURN16(conditions[i].variable);
        TURN32(conditions[i].value.i);
    }
}

/* ---- checking ----------------------------------------------------------- */

static bool name_ok(uint16_t name, uint32_t names)
{
    return name < names || name == DIALOGUE_ANY;
}

static bool lines_ok(const DialogueLine *lines, uint32_t count, const DialogueCondition *conditions,
                     uint32_t condition_count, uint32_t names, uint32_t topics)
{
    for (uint32_t i = 0; i < count; i++) {
        const DialogueLine *l = &lines[i];
        if (l->topic >= topics || !name_ok(l->race, names) || !name_ok(l->cls, names) ||
            !(name_ok(l->faction, names) || l->faction == DIALOGUE_NO_FACTION) ||
            !name_ok(l->player_faction, names) || !name_ok(l->cell, names) ||
            (uint32_t)l->first_condition + l->conditions > condition_count)
            return false;
        if (i > 0 &&
            (l[-1].topic > l->topic || (l[-1].topic == l->topic && l[-1].order >= l->order)))
            return false;
    }
    for (uint32_t i = 0; i < condition_count; i++)
        if (conditions[i].function >= ASK_COUNT ||
            (conditions[i].comparison & ~CONDITION_FLOAT) > 5 ||
            !name_ok(conditions[i].variable, names))
            return false;
    return true;
}

bool dialoguefile_open(void *file, size_t size, DialogueFile *out)
{
    memset(out, 0, sizeof *out);
    Header *h = file;
    if (size < sizeof *h || memcmp(h->magic, "GDLC", 4) != 0)
        return false;
    TURN16(h->version);
    if (h->version != VERSION)
        return false;
    /* One after another, the speakers first. */
    static const int k_layout[SECTIONS] = { SPEAKERS,   NAMES,    TOPICS,    LINES,
                                            CONDITIONS, FACTIONS, REACTIONS, TEXT };
    void *at[SECTIONS];
    uint32_t count[SECTIONS];
    size_t end = sizeof *h;
    for (int i = 0; i < SECTIONS; i++) {
        const int s = k_layout[i];
        TURN32(h->sections[s].offset);
        TURN32(h->sections[s].count);
        const uint32_t offset = h->sections[s].offset;
        count[s] = h->sections[s].count;
        if (offset < end || offset > size || offset % 4 != 0 ||
            count[s] > (size - offset) / k_sizes[s])
            return false;
        at[s] = (char *)file + offset;
        end = offset + count[s] * k_sizes[s];
    }
    const char *text = at[TEXT];
    const uint32_t text_size = count[TEXT];
    if (text_size == 0 || text[text_size - 1] != '\0' || h->sections[SPEAKERS].offset % 8 != 0)
        return false;

    uint32_t *names = at[NAMES];
    for (uint32_t i = 0; i < count[NAMES]; i++) {
        TURN32(names[i]);
        if (names[i] >= text_size)
            return false;
    }
    DialogueTopic *topics = at[TOPICS];
    for (uint32_t i = 0; i < count[TOPICS]; i++) {
        TURN32(topics[i].title);
        TURN16(topics[i].first);
        TURN16(topics[i].count);
        if (topics[i].title >= text_size ||
            (uint32_t)topics[i].first + topics[i].count > count[LINES])
            return false;
    }
    turn_lines(at[LINES], count[LINES], at[CONDITIONS], count[CONDITIONS]);
    if (!lines_ok(at[LINES], count[LINES], at[CONDITIONS], count[CONDITIONS], count[NAMES],
                  count[TOPICS]))
        return false;
    DialogueFaction *factions = at[FACTIONS];
    for (uint32_t i = 0; i < count[FACTIONS]; i++) {
        DialogueFaction *f = &factions[i];
        TURN16(f->id);
        TURN32(f->name);
        TURN16(f->first_reaction);
        TURN16(f->reactions);
        bool ok = f->id < count[NAMES] && f->name < text_size &&
                  (uint32_t)f->first_reaction + f->reactions <= count[REACTIONS];
        for (int r = 0; r < FACTION_RANKS; r++) {
            TURN32(f->rank_names[r]);
            TURN16(f->ranks[r].reputation);
            ok = ok && f->rank_names[r] < text_size;
        }
        if (!ok)
            return false;
    }
    FactionReaction *reactions = at[REACTIONS];
    for (uint32_t i = 0; i < count[REACTIONS]; i++) {
        TURN16(reactions[i].towards);
        TURN16(reactions[i].reaction);
        if (reactions[i].towards >= count[NAMES])
            return false;
    }
    SpeakerIndex *speakers = at[SPEAKERS];
    for (uint32_t i = 0; i < count[SPEAKERS]; i++) {
        TURN64(speakers[i].id);
        TURN32(speakers[i].offset);
        TURN32(speakers[i].size);
    }

    *out = (DialogueFile){
        .names = names,
        .topics = topics,
        .lines = at[LINES],
        .conditions = at[CONDITIONS],
        .factions = factions,
        .reactions = reactions,
        .speakers = speakers,
        .text = text,
        .name_count = (int)count[NAMES],
        .topic_count = (int)count[TOPICS],
        .line_count = (int)count[LINES],
        .condition_count = (int)count[CONDITIONS],
        .faction_count = (int)count[FACTIONS],
        .reaction_count = (int)count[REACTIONS],
        .speaker_count = (int)count[SPEAKERS],
    };
    return true;
}

bool dialoguefile_open_speaker(void *file, size_t size, const DialogueFile *common,
                               SpeakerFile *out)
{
    memset(out, 0, sizeof *out);
    SpeakerRecord *r = file;
    if (size < sizeof *r || memcmp(r->magic, "GDLS", 4) != 0)
        return false;
    TURN16(r->version);
    TURN16(r->race);
    TURN16(r->cls);
    TURN16(r->faction);
    TURN16(r->gold);
    TURN16(r->level);
    TURN16(r->lines);
    TURN16(r->conditions);
    TURN32(r->services);
    TURN16(r->name);
    TURN16(r->cls_name);
    TURN16(r->race_name);
    TURN16(r->rank_name);
    TURN16(r->script);
    TURN16(r->health);
    TURN16(r->magicka);
    TURN16(r->fatigue);
    TURN16(r->clothes);
    const uint32_t names = (uint32_t)common->name_count;
    if (r->version != VERSION || !name_ok(r->race, names) || !name_ok(r->cls, names) ||
        !name_ok(r->faction, names))
        return false;
    const size_t lines = r->lines * sizeof(DialogueLine),
                 conditions = r->conditions * sizeof(DialogueCondition);
    if (size - sizeof *r <= lines + conditions)
        return false;
    DialogueLine *own = (DialogueLine *)(r + 1);
    DialogueCondition *asks = (DialogueCondition *)(own + r->lines);
    const char *strings = (const char *)(asks + r->conditions);
    const size_t text = size - sizeof *r - lines - conditions;
    if (strings[text - 1] != '\0' || r->name >= text || r->cls_name >= text ||
        r->race_name >= text || r->rank_name >= text || r->script >= text)
        return false;
    turn_lines(own, r->lines, asks, r->conditions);
    if (!lines_ok(own, r->lines, asks, r->conditions, names, (uint32_t)common->topic_count))
        return false;
    *out = (SpeakerFile){ r, own, asks, strings };
    return true;
}

/* ---- looking things up -------------------------------------------------- */

static int lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* As the converter sorts them: byte by byte, ASCII letters as lower case. */
static int compare(const char *a, const char *b)
{
    while (*a && lower((unsigned char)*a) == lower((unsigned char)*b)) {
        a++;
        b++;
    }
    return lower((unsigned char)*a) - lower((unsigned char)*b);
}

const char *dialoguefile_name(const DialogueFile *file, int name)
{
    return name >= 0 && name < file->name_count ? file->text + file->names[name] : "";
}

const char *dialoguefile_title(const DialogueFile *file, int topic)
{
    return topic >= 0 && topic < file->topic_count ? file->text + file->topics[topic].title : "";
}

int dialoguefile_topic(const DialogueFile *file, const char *id)
{
    int low = 0, high = file->topic_count;
    while (low < high) {
        const int middle = (low + high) / 2;
        const int c = compare(dialoguefile_title(file, middle), id);
        if (c == 0)
            return middle;
        if (c < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return -1;
}

int dialoguefile_find_name(const DialogueFile *file, const char *name)
{
    int low = 0, high = file->name_count;
    while (low < high) {
        const int middle = (low + high) / 2;
        const int c = compare(dialoguefile_name(file, middle), name);
        if (c == 0)
            return middle;
        if (c < 0)
            low = middle + 1;
        else
            high = middle;
    }
    return -1;
}

const DialogueFaction *dialoguefile_faction(const DialogueFile *file, int name)
{
    for (int i = 0; i < file->faction_count; i++) /* some 27 */
        if (file->factions[i].id == name)
            return &file->factions[i];
    return NULL;
}

const SpeakerIndex *dialoguefile_speaker(const DialogueFile *file, uint64_t id)
{
    int low = 0, high = file->speaker_count;
    while (low < high) {
        const int middle = (low + high) / 2;
        if (file->speakers[middle].id == id)
            return &file->speakers[middle];
        if (file->speakers[middle].id < id)
            low = middle + 1;
        else
            high = middle;
    }
    return NULL;
}

const SpeakerIndex *dialoguefile_speaker_half(const DialogueFile *file, uint32_t half)
{
    int low = 0, high = file->speaker_count;
    while (low < high) { /* the first whose half isn't less */
        const int middle = (low + high) / 2;
        if ((uint32_t)(file->speakers[middle].id >> 32) < half)
            low = middle + 1;
        else
            high = middle;
    }
    return low < file->speaker_count && (uint32_t)(file->speakers[low].id >> 32) == half
               ? &file->speakers[low]
               : NULL;
}

static uint32_t be16(const uint8_t *p)
{
    return (uint32_t)(p[0] << 8 | p[1]);
}

bool dialoguefile_answer(const void *data, size_t size, uint32_t script, DialogueAnswer *out)
{
    const uint8_t *p = data;
    *out = (DialogueAnswer){ "", NULL, 0 };
    if (size < 4)
        return false;
    const size_t length = be16(p), programs = be16(p + 2), text = 4 + 8 * programs;
    if (text + length >= size || p[text + length] != '\0')
        return false;
    out->text = (const char *)p + text;
    for (size_t i = 0; i < programs; i++) {
        const uint8_t *e = p + 4 + 8 * i;
        const uint32_t of = be16(e) << 16 | be16(e + 2);
        const size_t at = be16(e + 4), bytes = be16(e + 6);
        if (at > size || bytes > size - at)
            return false;
        if (of == 0 || of == script) { /* the one for any script comes first */
            out->program = p + at;
            out->program_size = bytes;
        }
    }
    return true;
}
