/*
 * journaltext.h - the texts of the journal's window (game/journalbook.h) as
 * the game has them: the entries' from memory, what people said from the
 * pack's answers, with the names in them filled in.
 *
 * OpenMW keeps each text as it was filled in when it was written down or
 * said; here it's filled in again each time it's shown, so a %PCRank is the
 * player's rank now.
 *
 * What was said about a topic is read in one go as it's opened, as each read
 * takes the Wii some 10 ms: the converter keeps a topic's answers together.
 *
 * Memory: .bss, some 4 KB, and one block of 96 KB of MEM2 for a topic's
 * answers (the game's longest have 64 KB); what doesn't fit is read alone.
 */
#ifndef GUAR_GAME_JOURNALTEXT_H
#define GUAR_GAME_JOURNALTEXT_H

#include "game/journalbook.h"

/* During start-up: takes the memory. */
void journaltext_init(void);

/* Before a topic's sections are asked for. */
void journaltext_read_ahead(const JournalBook *topic);

/* NULL: the pack has no dialogue. */
const JournalBookHost *journaltext_host(void);

#endif
