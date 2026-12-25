/*
 * journal.h - what the player has come to know: how far they are in each
 * quest and the journal's entries (OpenMW's MWDialogue::Journal and Quest),
 * the topics they can ask about (DialogueManager's mKnownTopics), and what
 * people have told them about those.
 *
 * The quests and their entries are the game's (dialogue/quests.bin, docs/
 * formats.md, "Dialogue"); an entry's text is read when it's shown. Topics,
 * and who said what, are kept by the hashes of their IDs (core/pack.h's
 * pack_hash), so a save holds after the pack is built again.
 *
 * Plain C, tested on a PC (tests/host/test_journal.c, and against OpenMW's
 * own journal by tools/dialref). Memory: what journal_memory_size() says,
 * given by the caller (game/talking.c: MEM2, some 250 KB).
 */
#ifndef GUAR_GAME_JOURNAL_H
#define GUAR_GAME_JOURNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JOURNAL_KNOWN 8192u /* topics the player can know: a power of two; the game has 2,100 */
#define JOURNAL_HEARD 8192u /* answers remembered */

/* When something was written down: the game's calendar (world/gametime.h). */
typedef struct JournalDay {
    int passed; /* days since the game began */
    int month, day;
} JournalDay;

/* The memory a quests file needs; 0 if it isn't one. */
size_t journal_memory_size(const void *quests, size_t size);

/* Starts empty with the game's quests, which stay where they are in memory,
 * in memory of at least journal_memory_size() bytes, 8-byte aligned. */
bool journal_init(void *memory, size_t size, const void *quests, size_t quests_size);
void journal_clear(void);

/* A quest by its ID, whatever its case, or -1. */
int journal_quest(const char *id);
int journal_quest_count(void);

/* How far the player is in it: 0 before it begins (and for -1). */
int journal_index(int quest);
void journal_set_index(int quest, int index);
bool journal_finished(int quest);

/* A script's Journal: the quest gets as far as index (never back), and its
 * entry of that index goes into the journal, unless it's there already.
 * True: there's something new to read, which the player is told
 * (sJournalEntry). */
bool journal_add(int quest, int index, JournalDay when);

/* Entries in the journal so far. */
int journal_written(void);

/* The topics the player can ask about. False: no room. */
bool journal_knows(uint64_t topic);
bool journal_learn(uint64_t topic);
int journal_known(void);

/* Someone's answer about a topic (its line's ID's hash), once; called: their
 * name, by which the last one from them can be taken back (ClearInfoActor).
 * False: no room. */
bool journal_heard(uint64_t topic, uint32_t line, uint64_t who, const char *called);
void journal_unheard(uint64_t topic, const char *called);
int journal_heard_count(void);

/* Writes it all to buf in a fixed big-endian format (docs/formats.md,
 * "Journal"), returning the size, or 0 if buf is too small (NULL asks for
 * the size); replaces it with what's in buf: false (nothing changed) if it
 * isn't that, or is damaged. What the pack hasn't any more is left out. */
size_t journal_write(void *buf, size_t size);
bool journal_read(const void *buf, size_t size);

#endif
