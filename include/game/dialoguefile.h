/*
 * dialoguefile.h - the dialogue as the converter lays it out (tools/
 * converter/dialogue.py; docs/formats.md, "Dialogue"): what anyone who fits
 * can say, and what one speaker does.
 *
 * dialogue/common.gdl has the topics, the lines that don't name who says
 * them, what each asks for, and the factions; a speaker's part of dialogue/
 * speakers.bin what they are and the lines that name them. A line is where
 * OpenMW's ESM::DialInfo is one; its text and what it does are in dialogue/
 * answers.bin, read when it's said.
 *
 * Plain C, tested on a PC (tools/dialref). Memory: the files', which the caller holds; they
 * are used where they are (on a PC, whose numbers are the other way round,
 * turned round in place).
 */
#ifndef GUAR_GAME_DIALOGUEFILE_H
#define GUAR_GAME_DIALOGUEFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIALOGUE_ANY        0xFFFF /* a line doesn't ask for this */
#define DIALOGUE_NO_FACTION 0xFFFE /* a line for those of no faction */

typedef enum TopicType { /* ESM::Dialogue::Type */
                         TOPIC_TOPIC,
                         TOPIC_VOICE,
                         TOPIC_GREETING,
                         TOPIC_PERSUASION,
                         TOPIC_JOURNAL,
} TopicType;

/* Sorted by name, ASCII letters as lower case: a topic's index is its place. */
typedef struct DialogueTopic {
    uint32_t title;        /* in the text; its ID too */
    uint16_t first, count; /* its lines, of those anyone can say */
    uint8_t type;
    uint8_t reserved[3];
} DialogueTopic;

typedef struct DialogueLine {
    uint16_t topic;
    uint16_t order;                                    /* its place among all the topic's lines */
    uint16_t race, cls, faction, player_faction, cell; /* names, or DIALOGUE_ANY */
    int8_t rank, sex, player_rank;                     /* -1: any; sex: 0 a man, 1 a woman */
    uint8_t conditions;
    uint16_t first_condition;
    int16_t disposition; /* at least */
    uint16_t answer_size;
    uint32_t answer; /* where, in dialogue/answers.bin */
    uint32_t id;     /* its ID's hash: for the journal */
} DialogueLine;

/* ESM::DialogueCondition::Function */
typedef enum DialogueFunction {
    ASK_FACTION_REACTION_LOWEST = 0,
    ASK_FACTION_REACTION_HIGHEST,
    ASK_RANK_REQUIREMENT,
    ASK_REPUTATION,
    ASK_HEALTH_PERCENT,
    ASK_PC_REPUTATION,
    ASK_PC_LEVEL,
    ASK_PC_HEALTH_PERCENT,
    ASK_PC_MAGICKA,
    ASK_PC_FATIGUE,
    ASK_PC_STRENGTH,
    ASK_PC_BLOCK, /* to ASK_PC_HAND_TO_HAND, the skills in ESM::Skill's order */
    ASK_PC_HAND_TO_HAND = 37,
    ASK_PC_SEX,
    ASK_PC_EXPELLED,
    ASK_PC_COMMON_DISEASE,
    ASK_PC_BLIGHT_DISEASE,
    ASK_PC_CLOTHING_VALUE,
    ASK_PC_CRIME_LEVEL,
    ASK_SAME_SEX,
    ASK_SAME_RACE,
    ASK_SAME_FACTION,
    ASK_FACTION_RANK_DIFFERENCE,
    ASK_DETECTED,
    ASK_ALARMED,
    ASK_CHOICE,
    ASK_PC_INTELLIGENCE, /* to ASK_PC_LUCK, the other attributes in order */
    ASK_PC_LUCK = 57,
    ASK_PC_CORPRUS,
    ASK_WEATHER,
    ASK_PC_VAMPIRE,
    ASK_LEVEL,
    ASK_ATTACKED,
    ASK_TALKED_TO_PC,
    ASK_PC_HEALTH,
    ASK_CREATURE_TARGET,
    ASK_FRIEND_HIT,
    ASK_FIGHT,
    ASK_HELLO,
    ASK_ALARM,
    ASK_FLEE,
    ASK_SHOULD_ATTACK,
    ASK_WEREWOLF,
    ASK_PC_WEREWOLF_KILLS,
    /* with a variable */
    ASK_GLOBAL,
    ASK_LOCAL,
    ASK_JOURNAL,
    ASK_ITEM,
    ASK_DEAD,
    ASK_NOT_ID,
    ASK_NOT_FACTION,
    ASK_NOT_CLASS,
    ASK_NOT_RACE,
    ASK_NOT_CELL,
    ASK_NOT_LOCAL,
    ASK_COUNT
} DialogueFunction;

#define CONDITION_FLOAT 0x80 /* in comparison: the value is a float */

typedef struct DialogueCondition {
    uint8_t function;
    uint8_t comparison; /* 0 =, 1 !=, 2 >, 3 >=, 4 <, 5 <= */
    uint16_t variable;  /* a name, or DIALOGUE_ANY */
    union {
        int32_t i;
        float f;
    } value;
} DialogueCondition;

#define FACTION_RANKS 10

typedef struct FactionRank {
    uint8_t attributes[2], primary_skill, favoured_skill;
    int16_t reputation;
} FactionRank;

typedef struct DialogueFaction {
    uint16_t id;           /* a name */
    uint8_t attributes[2]; /* which its ranks ask for */
    int8_t skills[7];
    uint8_t hidden;
    uint32_t name, rank_names[FACTION_RANKS]; /* in the text */
    uint16_t first_reaction, reactions;
    FactionRank ranks[FACTION_RANKS];
} DialogueFaction;

typedef struct FactionReaction {
    uint16_t towards; /* a name */
    int16_t reaction;
} FactionReaction;

typedef struct SpeakerIndex {
    uint64_t id; /* pack_hash of it */
    uint32_t offset, size;
} SpeakerIndex;

typedef struct DialogueFile {
    const uint32_t *names; /* sorted: in the text */
    const DialogueTopic *topics;
    const DialogueLine *lines; /* that don't name who says them; by topic, then order */
    const DialogueCondition *conditions;
    const DialogueFaction *factions; /* sorted by id */
    const FactionReaction *reactions;
    const SpeakerIndex *speakers; /* sorted by id */
    const char *text;
    int name_count, topic_count, line_count, condition_count, faction_count, reaction_count,
        speaker_count;
} DialogueFile;

#define SPEAKER_NPC     1
#define SPEAKER_FEMALE  2
#define SPEAKER_TRAVELS 4 /* takes people to other places */
#define SPEAKER_DEAD    8 /* from the start: no health in their record */

/* What an NPC or creature is, to those it talks to. */
typedef struct SpeakerRecord {
    char magic[4];
    uint16_t version;
    uint16_t race, cls, faction; /* names, or DIALOGUE_ANY for none */
    uint16_t gold;
    int8_t rank; /* in its faction; -1: none */
    uint8_t flags;
    int16_t level;
    uint8_t disposition, reputation;
    uint16_t lines, conditions;
    uint32_t services; /* ESM::NPC::Services */
    uint8_t fight, flee, alarm, hello;
    uint16_t name, cls_name, race_name, rank_name, script; /* in its strings */
    uint8_t attributes[8];
    uint8_t skills[27];
    uint8_t reserved;
    uint16_t health, magicka, fatigue; /* 0 for an NPC whose stats the game works out */
    uint16_t clothes;                  /* what they have on is worth */
    uint16_t reserved2;
} SpeakerRecord;

typedef struct SpeakerFile {
    const SpeakerRecord *record;
    const DialogueLine *lines; /* that name it; by topic, then order */
    const DialogueCondition *conditions;
    const char *strings;
} SpeakerFile;

/* Finds the parts of a file in memory (8-byte aligned), having checked that
 * everything in it points inside it. False if something doesn't: damaged, or
 * another version's. */
bool dialoguefile_open(void *file, size_t size, DialogueFile *out);
bool dialoguefile_open_speaker(void *file, size_t size, const DialogueFile *common,
                               SpeakerFile *out);

const char *dialoguefile_name(const DialogueFile *file, int name); /* "" for DIALOGUE_ANY */
const char *dialoguefile_title(const DialogueFile *file, int topic);

/* A topic by its ID (any case), or -1. */
int dialoguefile_topic(const DialogueFile *file, const char *id);
/* A name's index, or -1. */
int dialoguefile_find_name(const DialogueFile *file, const char *name);
const DialogueFaction *dialoguefile_faction(const DialogueFile *file, int name);
const SpeakerIndex *dialoguefile_speaker(const DialogueFile *file, uint64_t id);
/* The same by the first half of the hash, which is all the journal keeps. */
const SpeakerIndex *dialoguefile_speaker_half(const DialogueFile *file, uint32_t half);

/* An answer (dialogue/answers.bin): its text, and the compiled result for a
 * speaker with this script (its hash as scriptlocals_hash, 0 for none), or
 * NULL. False if it's damaged. */
typedef struct DialogueAnswer {
    const char *text;
    const void *program;
    size_t program_size;
} DialogueAnswer;
bool dialoguefile_answer(const void *data, size_t size, uint32_t script, DialogueAnswer *out);

#endif
