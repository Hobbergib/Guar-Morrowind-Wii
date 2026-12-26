/*
 * talking.h - talking to people: the game's side of a conversation
 * (game/talk.h). Someone the player uses, or whom a script has greet them
 * (ForceGreeting), is spoken to: what they say is read from the pack as they
 * say it, and goes into the log the window shows (ui/talkview.h).
 *
 * While a talk is open the world waits, as for every window of OpenMW's
 * (isGuiMode): nobody moves and no time passes, but scripts run. It ends when
 * the player says goodbye, or the one they talk to is deleted.
 *
 * An answer's result is a script run on whoever says it. OpenMW stops one at
 * a function it doesn't have; Guar hasn't all of the game's yet, and goes on
 * past those that give nothing back, so that a talk still ends, asks and
 * moves quests on where OpenMW's does (the log names them).
 *
 * Memory: MEM2, once: the topics and what anyone can say (dialogue/
 * common.gdl, 440 KB in the game), each person's own lines (dialogue/
 * speakers.bin, 1 MB), the quests (dialogue/quests.bin) and the journal
 * (game/journal.h), and a talk's own part: the answer being said and the
 * log, some 130 KB.
 */
#ifndef GUAR_GAME_TALKING_H
#define GUAR_GAME_TALKING_H

#include <stdbool.h>
#include <stdint.h>

#include "game/talk.h"
#include "game/talkers.h"
#include "game/talklog.h"
#include "script/scripttarget.h"

/* Reads the dialogue. Call after gamedata_init() and the game settings. */
void talking_init(void);

/* Asks for a talk with someone: it begins at the next talking_update(), if
 * they've anything to say. */
void talking_to(const ScriptTarget *who);

/* Once a frame, after the scripts: a talk that was asked for begins, and one
 * whose speaker is gone ends. */
void talking_update(void);

bool talking_is_open(void);
void talking_end(void);

/* For the window. The talk, what's been said, who speaks, how much they like
 * the player (0 to 100; -1: a creature, that doesn't say), and the topics to
 * ask about: a bit each, as talk_topics(). talking_changes() is another
 * number when any of it has changed, talking_number() with each talk. */
const Talk *talking_talk(void);
const TalkLog *talking_log(void);
const char *talking_name(void);
int talking_disposition(void);
const uint8_t *talking_topics(int *count);
uint32_t talking_changes(void);
uint32_t talking_number(void);

/* The player asks about a topic, or picks a choice (by its place). */
void talking_ask(int topic);
void talking_choose(int choice);

/* The words about the two in a text a run says (game/talkers.h): target is
 * the run's. */
const char *talking_word(const ScriptTarget *target, TalkersWord word);

/* For the journal, which shows what was said before (game/journaltext.h): the
 * dialogue (NULL: the pack has none), an answer's text as the pack has it
 * (NULL: it can't be read; valid until the next), and a text filled in with
 * the names of whoever said it (NULL: nobody known). */
const DialogueFile *talking_file(void);
const char *talking_answer_text(const DialogueLine *line);
/* Part of the answers' file, for many of them in one read: a line's is at its
 * answer. */
bool talking_read_answers(uint32_t from, void *to, uint32_t size);
void talking_quote(const SpeakerFile *who, const char *text, char *out, size_t size);

/* For scripts. False: there's no such topic, or quest. who: whom the script
 * runs on. */
bool talking_add_topic(const char *id);
bool talking_journal(const char *quest, int index, const ScriptTarget *who);
void talking_add_choice(const char *text, int value);
void talking_say_goodbye(void);
void talking_clear_info(const ScriptTarget *who);

/* A message for the player: in a talk it's part of it. False: no talk. */
bool talking_message(const char *text);

#endif
