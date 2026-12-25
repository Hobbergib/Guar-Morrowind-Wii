/*
 * dialoguefilter.h - which of a topic's lines someone says: OpenMW's
 * dialogue filter (apps/openmw/mwdialogue/filter.cpp). The first line, in
 * the topic's order, that fits who the speaker is, who the player is, what
 * it asks about the world, and how much the speaker likes the player.
 *
 * It knows the game only by what it's given here, and never changes it.
 * Plain C, compared with OpenMW's own code on a PC (tools/dialref). Memory:
 * none of its own.
 */
#ifndef GUAR_GAME_DIALOGUEFILTER_H
#define GUAR_GAME_DIALOGUEFILTER_H

#include "game/dialoguefile.h"

#define DIALOGUE_FACTIONS 32 /* more than the game has */

typedef struct DialogueMembership { /* of one of the player's factions */
    int faction;                    /* a name */
    int rank, reputation;
    bool expelled;
} DialogueMembership;

/* The player, as lines ask about them. */
typedef struct DialoguePlayer {
    int race; /* a name (dialoguefile_find_name), or -1 */
    bool female;
    int level, reputation, bounty;
    float attributes[8], skills[27];           /* as they are now */
    float base_attributes[8], base_skills[27]; /* for a faction's ranks */
    float health, most_health, magicka, fatigue;
    int clothing_value;
    bool common_disease, blight_disease, corprus, vampire;
    int werewolf_kills;
    DialogueMembership factions[DIALOGUE_FACTIONS]; /* sorted by name, as OpenMW's map */
    int faction_count;
    const char *cell; /* as OpenMW's World::getCellName */
    bool outside;     /* an exterior, or an interior that behaves like one */
    int weather;
} DialoguePlayer;

/* The speaker, as they are now: the rest is in their record. */
typedef struct DialogueSpeaker {
    const char *id;
    const char *cell;
    int disposition; /* derived: 0 to 100 */
    int fight, hello, alarm, flee;
    float health, most_health;
    int friendly_hits;
    int target;     /* whom they fight: 0 nobody, or a person; 1 a creature, 2 a werewolf */
    bool talked_to; /* they've talked to the player before */
    bool alarmed, sees_player, attacked, aggressive, werewolf;
    bool has_script;
} DialogueSpeaker;

typedef union DialogueValue {
    int i;
    float f;
} DialogueValue;

/* What else lines ask, by name (IDs in lower case). */
typedef struct DialogueWorld {
    void *of;
    int (*journal)(void *of, const char *quest);
    int (*items)(void *of, const char *id); /* the player has */
    int (*dead)(void *of, const char *id);  /* have died so far */
    /* Whether there's such a global variable, and its value. */
    bool (*global)(void *of, const char *name, float *value);
    /* The speaker's script's variable: ' ' if it has none of this name, 'f'
     * (in value->f), or 's' or 'l' (in value->i). */
    char (*local)(void *of, const char *name, DialogueValue *value);
    /* How a faction feels about another (names). */
    int (*reaction)(void *of, int faction, int towards);
} DialogueWorld;

typedef struct DialogueTalk {
    const DialogueFile *file;
    const SpeakerFile *speaker;
    const DialoguePlayer *player;
    const DialogueSpeaker *now;
    const DialogueWorld *world;
    int choice; /* the answer the player gave, or -1 */
} DialogueTalk;

typedef struct DialogueFound {
    const DialogueLine *line; /* NULL: nothing to say */
    int topic;                /* its own: "Info Refusal" if that's what they say */
} DialogueFound;

/* Filter::search: what they say about a topic. With refusal, someone who'd
 * have something to say but doesn't like the player enough says a line of
 * "Info Refusal" instead. invert: only below the lines' dispositions (what
 * refuses a service). */
DialogueFound dialoguefilter_search(const DialogueTalk *talk, int topic, bool refusal, bool invert);

/* The same in two steps, for looking through every topic: "Info Refusal" is
 * the same for all of them. refused: a line would fit but for how much they
 * like the player. */
const DialogueLine *dialoguefilter_find(const DialogueTalk *talk, int topic, bool invert,
                                        bool *refused);

/* MechanicsManager::getDerivedDisposition: how much the speaker likes the
 * player, 0 to 100. base: their own feelings so far, which persuasion
 * changes; the settings are the game's (fDispRaceMod...). */
typedef struct DispositionSettings {
    float race, personality_mult, personality_base, rank_mult, rank_base, faction, crime, disease,
        weapon_drawn;
} DispositionSettings;
int dialoguefilter_disposition(const DialogueTalk *talk, int base, bool weapon_drawn, float charm,
                               const DispositionSettings *s, bool clamp);

#endif
