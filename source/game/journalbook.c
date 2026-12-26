#include <stdio.h>
#include <string.h>

#include "core/pack.h"
#include "game/journalbook.h"

#define GAP 30.0f /* below an entry: sectionBreak(30) */

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

/* Misc::StringUtils::ciLess: as on a PC, where a char has a sign, accented
 * letters come before the others. */
static bool before(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return *b && (!*a || (signed char)lower(*a) < (signed char)lower(*b));
}

static uint32_t topic_half(const DialogueFile *file, int topic)
{
    return (uint32_t)(pack_hash(dialoguefile_title(file, topic)) >> 32);
}

void journalbook_open(JournalBook *book, JournalBookKind kind, int about, const DialogueFile *file)
{
    book->kind = kind;
    book->about = about;
    book->count = kind == JOURNALBOOK_ALL ? journal_written() : 0;
    if (kind == JOURNALBOOK_QUEST)
        for (int i = 0; i < journal_written() && book->count < JOURNALBOOK_ITEMS; i++)
            if (journal_namesakes(journal_entry(i).quest, about))
                book->items[book->count++] = (uint16_t)i;
    if (kind == JOURNALBOOK_TOPIC) {
        const uint32_t topic = topic_half(file, about);
        for (int i = 0; i < journal_heard_count() && book->count < JOURNALBOOK_ITEMS; i++)
            if (journal_heard_at(i).topic == topic)
                book->items[book->count++] = (uint16_t)i;
    }
}

int journalbook_sections(const JournalBook *book)
{
    if (book->kind == JOURNALBOOK_ALL)
        return book->count ? book->count : 1;
    return 1 + book->count; /* what it's about first */
}

/* JournalEntryImpl::timestamp, DateTimeManager::getMonthName. */
static void date(const JournalBookHost *host, const JournalDay *when, char *out, size_t size)
{
    static const char *const k_months[12][2] = {
        { "sMonthMorningstar", "Morning Star" }, { "sMonthSunsdawn", "Sun's Dawn" },
        { "sMonthFirstseed", "First Seed" },     { "sMonthRainshand", "Rain's Hand" },
        { "sMonthSecondseed", "Second Seed" },   { "sMonthMidyear", "Midyear" },
        { "sMonthSunsheight", "Sun's Height" },  { "sMonthLastseed", "Last Seed" },
        { "sMonthHeartfire", "Hearthfire" },     { "sMonthFrostfall", "Frostfall" },
        { "sMonthSunsdusk", "Sun's Dusk" },      { "sMonthEveningstar", "Evening Star" },
    };
    char month[32] = "";
    if (when->month >= 0 && when->month < 12)
        snprintf(month, sizeof month, "%s",
                 host->setting(host->of, k_months[when->month][0], k_months[when->month][1]));
    snprintf(out, size, "%d %s (%s %d)", when->day, month, host->setting(host->of, "sDay", "Day"),
             when->passed);
}

void journalbook_section(const JournalBook *book, const JournalBookHost *host, int number,
                         char *room, size_t size, BookSection *out, size_t *words)
{
    *out = (BookSection){ "", "", GAP };
    *words = 0;
    if (book->kind == JOURNALBOOK_ALL && !book->count) { /* createEmptyJournalBook */
        *out = (BookSection){ "You have no journal entries!",
                              "You should have gone though the starting quest and got an initial "
                              "quest.",
                              0.0f };
        return;
    }
    if (book->kind == JOURNALBOOK_ALL) {
        const JournalEntry e = journal_entry(number);
        date(host, &e.when, room, size);
        out->heading = room;
        out->text = host->entry(host->of, &e);
        return;
    }
    if (number == 0) { /* what it's about */
        out->heading = book->kind == JOURNALBOOK_QUEST
                           ? journal_name(book->about)
                           : dialoguefile_title(host->file, book->about);
        out->gap = 0.0f;
        return;
    }
    const int item = book->items[number - 1];
    if (book->kind == JOURNALBOOK_QUEST) {
        const JournalEntry e = journal_entry(item);
        out->text = host->entry(host->of, &e);
        return;
    }
    const JournalHeard h = journal_heard_at(item);
    const char *who, *text;
    if (!host->heard(host->of, book->about, &h, &who, &text))
        return; /* nothing: it takes no room */
    const int name = snprintf(room, size, "%.96s, \"", who);
    snprintf(room + name, size - (size_t)name, "%s\"", text);
    out->text = room;
    *words = (size_t)name;
}

/* ---- the lists ----------------------------------------------------------- */

bool journalbook_quest_over(int quest)
{
    for (int q = 0; q < journal_quest_count(); q++)
        if (journal_finished(q) && journal_namesakes(q, quest))
            return true;
    return false;
}

/* JournalViewModel::visitQuestNames, then MWList::sort. Of quests that share a
 * name the first by ID spells it, as OpenMW goes through them. */
int journalbook_quests(bool running, uint16_t *out, int most)
{
    int count = 0;
    for (int q = 0; q < journal_quest_count(); q++) {
        if (!journal_started(q) || !journal_name(q)[0])
            continue;
        int same = 0;
        while (same < count && !journal_namesakes(out[same], q))
            same++;
        if (same == count && count == most)
            continue;
        if (same == count)
            out[count++] = (uint16_t)q;
        else if (before(journal_quest_id(q), journal_quest_id(out[same])))
            out[same] = (uint16_t)q;
    }
    int kept = 0;
    for (int i = 0; i < count; i++) {
        const uint16_t quest = out[i];
        if (running && journalbook_quest_over(quest))
            continue;
        int at = kept++; /* into its place among those before it */
        for (; at > 0 && before(journal_name(quest), journal_name(out[at - 1])); at--)
            out[at] = out[at - 1];
        out[at] = quest;
    }
    return kept;
}

void journalbook_topics(const DialogueFile *file, uint8_t *bits)
{
    memset(bits, 0, (size_t)(file->topic_count + 7) / 8);
    const int heard = journal_heard_count();
    for (int t = 0; heard && t < file->topic_count; t++) {
        const uint32_t half = topic_half(file, t);
        for (int i = 0; i < heard; i++) {
            if (journal_heard_at(i).topic != half)
                continue;
            bits[t / 8] |= (uint8_t)(1u << (t % 8));
            break;
        }
    }
}

int journalbook_topics_with(const DialogueFile *file, const uint8_t *bits, char letter,
                            uint16_t *out, int most)
{
    int count = 0;
    for (int t = 0; t < file->topic_count && count < most; t++)
        if ((bits[t / 8] >> (t % 8) & 1) && lower(dialoguefile_title(file, t)[0]) == lower(letter))
            out[count++] = (uint16_t)t;
    return count;
}
