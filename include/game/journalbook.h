/*
 * journalbook.h - what the journal's window shows: everything written down,
 * by date; one quest; or what people have said about a topic (OpenMW's
 * JournalViewModel and JournalBooks). Its pages: game/bookpages.h.
 *
 * Quests go by their names, as OpenMW's do: those that share one are one
 * quest here, over once any of them is, and one without a name isn't listed.
 *
 * Plain C, compared with OpenMW's own by tools/dialref. Memory: the caller's.
 */
#ifndef GUAR_GAME_JOURNALBOOK_H
#define GUAR_GAME_JOURNALBOOK_H

#include "game/bookpages.h"
#include "game/dialoguefile.h"
#include "game/journal.h"

#define JOURNALBOOK_ITEMS 1024 /* a quest's entries, or a topic's answers */

typedef enum JournalBookKind {
    JOURNALBOOK_ALL,   /* everything; without anything: OpenMW's words for that */
    JOURNALBOOK_QUEST, /* about: a quest */
    JOURNALBOOK_TOPIC, /* about: a topic, by its place in the dialogue */
} JournalBookKind;

typedef struct JournalBook {
    JournalBookKind kind;
    int about;
    int count;
    uint16_t items[JOURNALBOOK_ITEMS]; /* in the journal, or among what was heard; ALL: unused */
} JournalBook;

/* What the contents need from the game. The texts have their names filled in,
 * and are valid until the next call. */
typedef struct JournalBookHost {
    void *of;
    const DialogueFile *file;
    const char *(*setting)(void *of, const char *name, const char *otherwise);
    const char *(*entry)(void *of, const JournalEntry *entry);
    /* What someone said about a topic, and their name. False: the pack hasn't
     * it any more. */
    bool (*heard)(void *of, int topic, const JournalHeard *heard, const char **who,
                  const char **text);
} JournalBookHost;

void journalbook_open(JournalBook *book, JournalBookKind kind, int about, const DialogueFile *file);
int journalbook_sections(const JournalBook *book);

/* A section: a heading (a date, a name), its text, or both. room is for
 * putting them together, over 100 bytes: they point into it, or are the host's. words: where
 * the text's own words begin, after who says it. */
void journalbook_section(const JournalBook *book, const JournalBookHost *host, int number,
                         char *room, size_t size, BookSection *out, size_t *words);

/* The quests' names, sorted: one quest for each. running: only those that
 * aren't over. Returns how many. */
int journalbook_quests(bool running, uint16_t *out, int most);
bool journalbook_quest_over(int quest);

/* The topics people have said something about: a bit each, in (topic_count +
 * 7) / 8 bytes; and those that begin with a letter, in order. */
void journalbook_topics(const DialogueFile *file, uint8_t *bits);
int journalbook_topics_with(const DialogueFile *file, const uint8_t *bits, char letter,
                            uint16_t *out, int most);

#endif
