/*
 * journaltext.h - the texts of the journal's window (game/journalbook.h) as
 * the game has them: the entries' from memory, what people said from the
 * pack's answers, with the names in them filled in.
 *
 * OpenMW keeps each text as it was filled in when it was written down or
 * said; here it's filled in again each time it's shown, so a %PCRank is the
 * player's rank now.
 *
 * Memory: .bss, some 4 KB.
 */
#ifndef GUAR_GAME_JOURNALTEXT_H
#define GUAR_GAME_JOURNALTEXT_H

#include "game/journalbook.h"

/* NULL: the pack has no dialogue. */
const JournalBookHost *journaltext_host(void);

#endif
