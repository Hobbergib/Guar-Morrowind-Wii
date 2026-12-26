/*
 * talk.h - a conversation: OpenMW's DialogueManager (apps/openmw/mwdialogue/
 * dialoguemanagerimp.cpp). Someone greets the player; the player asks about
 * topics both know, and answers questions; what's said can do things (its
 * result, a script), bring up choices, name new topics, or end the talk.
 *
 * It knows the game only by its host, which reads what's said from the
 * card, runs results, and keeps what the player knows. The host of the game
 * is game/talking.c; the window is ui/talkview.c. Plain C, compared with
 * OpenMW's own over made-up talks on a PC (tools/dialref).
 *
 * Memory: the caller's Talk, some 6 KB.
 */
#ifndef GUAR_GAME_TALK_H
#define GUAR_GAME_TALK_H

#include "game/dialoguefile.h"
#include "game/dialoguefilter.h"

#define TALK_TOPICS       16384 /* a game's topics, at most: a bit each */
#define TALK_CHOICES      32
#define TALK_CHOICE_BYTES 3072 /* the choices' texts, together */
#define TALK_LINKS        128  /* topics one answer can name */

typedef struct TalkHost {
    void *of;
    /* Before lines are looked through: the globals they ask about
     * (World::updateDialogueGlobals), and the player and the speaker as they
     * are now (what the talk's DialogueTalk points to). */
    void (*refresh)(void *of);
    /* A line's text and result: they stay until the next is asked for. */
    bool (*answer)(void *of, const DialogueLine *line, DialogueAnswer *out);
    /* Something's said: under a title, or NULL. The text is as it was
     * written, with its %Names. */
    void (*said)(void *of, const char *title, const char *text);
    /* Its result runs, on the speaker: it can call talk_add_choice(), ... */
    void (*run)(void *of, const DialogueAnswer *answer);
    void (*met)(void *of); /* they've talked now */
    /* The topics the player can ask about, and what they were told. */
    bool (*knows)(void *of, int topic);
    void (*learn)(void *of, int topic);
    void (*heard)(void *of, int topic, const DialogueLine *line);
    const char *(*setting)(void *of, const char *name); /* a game setting's text */
} TalkHost;

typedef struct TalkChoice {
    int value;
    const char *text;
} TalkChoice;

typedef struct Talk {
    const TalkHost *host;
    DialogueTalk who; /* its file, speaker, player and world are the host's */
    int last_topic;   /* what was talked about last, or -1 */
    bool in_choice, goodbye;
    int choice_count;
    TalkChoice choices[TALK_CHOICES];
    int refusal; /* the "Info Refusal" topic */
    size_t choice_used;
    char choice_text[TALK_CHOICE_BYTES];
    uint8_t answers[TALK_TOPICS / 8]; /* the topics the speaker has an answer about */
} Talk;

/* Someone is spoken to: their greeting is said and done. False if they have
 * none, so there's no talk. who: the file, the speaker, the player and the
 * world (its choice is the talk's own business). */
bool talk_start(Talk *talk, const TalkHost *host, const DialogueTalk *who);

/* The player asks about a topic: nothing happens while there's a choice to
 * make. */
void talk_ask(Talk *talk, int topic);

/* The player answers: a choice's value. */
void talk_choose(Talk *talk, int value);

/* What the speaker says about a topic of any kind, the result of a
 * persuasion's too (DialogueManager::executeTopic). */
void talk_execute(Talk *talk, int topic);

/* The topics to ask about now, both knowing them: a bit each into out (room
 * for TALK_TOPICS / 8 bytes). Returns how many. */
int talk_topics(Talk *talk, uint8_t *out);

/* For results: Choice and Goodbye. */
void talk_add_choice(Talk *talk, const char *text, int value);
void talk_goodbye(Talk *talk);

#endif
