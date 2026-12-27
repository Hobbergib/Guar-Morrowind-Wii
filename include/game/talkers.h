/*
 * talkers.h - the two in a talk, as the dialogue's lines ask about them
 * (game/dialoguefilter.h): what the player is and does, what the one they
 * talk to is and feels, and the world's answers (quests, variables, who has
 * died).
 *
 * Until the game has a character of its own to create (Phase 10), the player
 * is the game's record of that name, as OpenMW's is when it starts without a
 * new game: a dark elf, an acrobat of level 1, in no faction, in the
 * clothes they came in. What they carry: game/inventory.h.
 *
 * Memory: some 300 bytes of .bss; the files are the caller's.
 */
#ifndef GUAR_GAME_TALKERS_H
#define GUAR_GAME_TALKERS_H

#include "game/dialoguefilter.h"
#include "script/scriptstore.h"
#include "script/scripttarget.h"

/* The dialogue's own file, and everyone's (dialogue/speakers.bin), which
 * both stay in memory; finds the player's record. */
void talkers_init(const DialogueFile *file, void *speakers, size_t size);

/* Someone's part of it, by their ID. False: they aren't in it, or it's
 * damaged. */
bool talkers_open(const char *id, SpeakerFile *out);

/* The same by the first half of their ID's hash (the journal's). */
bool talkers_open_half(uint32_t half, SpeakerFile *out);

/* Their record; NULL: none. */
const SpeakerRecord *talkers_record(const char *id);

/* What someone feels about the player now (MechanicsManager::
 * getDerivedDisposition), and what they do of their own accord, which
 * scripts change (NpcStats::getBaseDisposition); 0 for a creature. */
int talkers_disposition(const ScriptTarget *who);
int talkers_own_feelings(const ScriptTarget *who);
bool talkers_set_feelings(const ScriptTarget *who, int disposition);

/* World::updateDialogueGlobals: what the player owes for their crimes, and
 * whether they can pay it. */
void talkers_update_globals(void);

/* Fills in talk's player, speaker and world for talking to who, whose own
 * script (NULL: none) is the one its variables are of. talk->file and
 * talk->speaker are set. Valid until the next call. */
void talkers_meet(DialogueTalk *talk, const ScriptTarget *who, const LoadedScript *script,
                  bool talked_to);

/* The words of a text that are about the two (%Name, %PCRank...), as
 * OpenMW's InterpreterContext has them: "%" for a rank or faction someone
 * hasn't, "" where nothing's known. speaker: the one who says it, or NULL. */
typedef enum TalkersWord {
    WORD_NAME,
    WORD_RACE,
    WORD_CLASS,
    WORD_FACTION,
    WORD_RANK,
    WORD_PC_NAME,
    WORD_PC_RACE,
    WORD_PC_CLASS,
    WORD_PC_RANK,
    WORD_PC_NEXT_RANK,
} TalkersWord;
const char *talkers_word(const SpeakerFile *speaker, TalkersWord word);

#endif
