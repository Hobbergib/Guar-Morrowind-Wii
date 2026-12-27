#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/log.h"
#include "core/pack.h"
#include "game/inventory.h"
#include "game/journal.h"
#include "game/talkers.h"
#include "scene/cellview.h"
#include "script/scriptrun.h"
#include "world/globals.h"
#include "world/gmst.h"
#include "world/orders.h"
#include "world/relations.h"

#define PLAYER_ID "player"

static const DialogueFile *s_file;
static uint8_t *s_speakers; /* dialogue/speakers.bin */
static size_t s_speakers_size;
static DialoguePlayer s_player;
static char s_player_name[32], s_player_race[32], s_player_class[32];

static DialogueSpeaker s_speaker;
static DialogueWorld s_world;
static const LoadedScript *s_script; /* the speaker's */
static ScriptLocalsView s_locals;

/* The Wii's numbers are the file's, so opening one again changes nothing. */
static bool open_at(const SpeakerIndex *at, SpeakerFile *out)
{
    return at && at->offset <= s_speakers_size && at->size <= s_speakers_size - at->offset &&
           dialoguefile_open_speaker(s_speakers + at->offset, at->size, s_file, out);
}

bool talkers_open(const char *id, SpeakerFile *out)
{
    return open_at(s_file ? dialoguefile_speaker(s_file, pack_hash(id)) : NULL, out);
}

bool talkers_open_half(uint32_t half, SpeakerFile *out)
{
    return open_at(s_file && half ? dialoguefile_speaker_half(s_file, half) : NULL, out);
}

/* ---- the player ---------------------------------------------------------- */

static void read_player(void)
{
    memset(&s_player, 0, sizeof s_player);
    s_player.race = -1;
    s_player.level = 1;
    s_player.health = s_player.most_health = 1.0f;
    SpeakerFile who;
    if (!talkers_open(PLAYER_ID, &who)) {
        log_warn("talk", "the pack's dialogue has no player");
        return;
    }
    const SpeakerRecord *r = who.record;
    s_player.race = r->race;
    s_player.female = r->flags & SPEAKER_FEMALE;
    s_player.level = r->level;
    s_player.reputation = r->reputation;
    for (int i = 0; i < 8; i++)
        s_player.attributes[i] = s_player.base_attributes[i] = r->attributes[i];
    for (int i = 0; i < 27; i++)
        s_player.skills[i] = s_player.base_skills[i] = r->skills[i];
    s_player.health = s_player.most_health = r->health ? (float)r->health : 1.0f;
    s_player.magicka = r->magicka;
    s_player.fatigue = r->fatigue;
    s_player.clothing_value = r->clothes;
    snprintf(s_player_name, sizeof s_player_name, "%s", who.strings + r->name);
    snprintf(s_player_race, sizeof s_player_race, "%s", who.strings + r->race_name);
    snprintf(s_player_class, sizeof s_player_class, "%s", who.strings + r->cls_name);
}

void talkers_init(const DialogueFile *file, void *speakers, size_t size)
{
    s_file = file;
    s_speakers = speakers;
    s_speakers_size = size;
    read_player();
}

void talkers_update_globals(void)
{
    const int gold = inventory_count("gold_001");
    int discount = (int)((float)s_player.bounty * gmst_float("fCrimeGoldDiscountMult", 0.5f));
    int turn_in = (int)((float)s_player.bounty * gmst_float("fCrimeGoldTurnInMult", 0.9f));
    if (s_player.bounty > 0) {
        discount = discount > 1 ? discount : 1;
        turn_in = turn_in > 1 ? turn_in : 1;
    }
    globals_set_int("PCHasCrimeGold", s_player.bounty <= gold);
    globals_set_int("PCHasGoldDiscount", discount <= gold);
    globals_set_int("CrimeGoldDiscount", discount);
    globals_set_int("CrimeGoldTurnIn", turn_in);
    globals_set_int("PCHasTurnIn", turn_in <= gold);
}

/* ---- what the lines ask of the world ------------------------------------- */

static int journal_of(void *of, const char *quest)
{
    (void)of;
    return journal_index(journal_quest(quest));
}

static int carried(void *of, const char *id)
{
    (void)of;
    return inventory_count(id);
}

/* Nobody dies yet. */
static int none(void *of, const char *id)
{
    (void)of;
    (void)id;
    return 0;
}

static bool global_value(void *of, const char *name, float *value)
{
    (void)of;
    if (globals_type(name) == ' ')
        return false;
    *value = globals_get_float(name);
    return true;
}

static char local_value(void *of, const char *name, DialogueValue *value)
{
    (void)of;
    if (!s_script)
        return ' ';
    int i = scriptstore_local_index(s_script, 's', name);
    if (i >= 0) {
        value->i = i < s_locals.count[0] ? s_locals.shorts[i] : 0;
        return 's';
    }
    i = scriptstore_local_index(s_script, 'l', name);
    if (i >= 0) {
        value->i = i < s_locals.count[1] ? s_locals.longs[i] : 0;
        return 'l';
    }
    i = scriptstore_local_index(s_script, 'f', name);
    if (i >= 0) {
        value->f = i < s_locals.count[2] ? s_locals.floats[i] : 0.0f;
        return 'f';
    }
    return ' ';
}

static int reaction(void *of, int faction, int towards)
{
    (void)of;
    const DialogueFaction *f = dialoguefile_faction(s_file, faction);
    for (int i = 0; f && i < f->reactions; i++) {
        const FactionReaction *r = &s_file->reactions[f->first_reaction + i];
        if (r->towards == towards)
            return r->reaction;
    }
    return 0;
}

/* ---- the one they talk to ------------------------------------------------ */

const SpeakerRecord *talkers_record(const char *id)
{
    /* only its numbers, which need no looking over */
    const SpeakerIndex *at = s_file ? dialoguefile_speaker(s_file, pack_hash(id)) : NULL;
    return at && at->offset <= s_speakers_size && at->size <= s_speakers_size - at->offset &&
                   at->size >= sizeof(SpeakerRecord)
               ? (const SpeakerRecord *)(s_speakers + at->offset)
               : NULL;
}

int talkers_own_feelings(const ScriptTarget *who)
{
    const SpeakerRecord *r = talkers_record(who->object);
    return r && (r->flags & SPEAKER_NPC) ? relations_disposition(who->ref, r->disposition) : 0;
}

bool talkers_set_feelings(const ScriptTarget *who, int disposition)
{
    const SpeakerRecord *r = talkers_record(who->object);
    return !r || !(r->flags & SPEAKER_NPC) || relations_set_disposition(who->ref, disposition);
}

static int derived(const SpeakerFile *speaker, int own)
{
    const DispositionSettings settings = {
        .race = gmst_float("fDispRaceMod", 5.0f),
        .personality_mult = gmst_float("fDispPersonalityMult", 0.5f),
        .personality_base = gmst_float("fDispPersonalityBase", 50.0f),
        .rank_mult = gmst_float("fDispFactionRankMult", 0.5f),
        .rank_base = gmst_float("fDispFactionRankBase", 1.0f),
        .faction = gmst_float("fDispFactionMod", 3.0f),
        .crime = gmst_float("fDispCrimeMod", 0.0f),
        .disease = gmst_float("fDispDiseaseMod", -10.0f),
        .weapon_drawn = gmst_float("fDispWeaponDrawn", -5.0f),
    };
    s_world.reaction = reaction;
    const DialogueTalk talk = {
        .file = s_file, .speaker = speaker, .player = &s_player, .world = &s_world
    };
    return dialoguefilter_disposition(&talk, own, false, 0.0f, &settings, true);
}

int talkers_disposition(const ScriptTarget *who)
{
    const SpeakerFile speaker = { .record = talkers_record(who->object) };
    if (!speaker.record || !(speaker.record->flags & SPEAKER_NPC))
        return 0;
    return derived(&speaker, talkers_own_feelings(who));
}

/* isAggressive (apps/openmw/mwmechanics/combat.cpp): whether they'd attack
 * the player on sight. */
static bool aggressive(const SpeakerRecord *r, const ScriptTarget *who, int disposition)
{
    ScriptTarget player;
    scriptrun_player(&player);
    const bool npc = r->flags & SPEAKER_NPC;
    f32 d2 = 0.0f;
    for (int k = 0; k < 3; k++)
        d2 += (who->pos[k] - player.pos[k]) * (who->pos[k] - player.pos[k]);
    const f32 distance = (f32)gmst_int("iFightDistanceBase", 20) -
                         gmst_float("fFightDistanceMultiplier", 0.005f) * sqrtf(d2);
    const f32 liking =
        (50.0f - (npc ? (f32)disposition : 50.0f)) * gmst_float("fFightDispMult", 0.2f);
    int fight = r->fight + (int)(distance + liking);
    if (npc && globals_get_int("PCKnownWerewolf"))
        fight += gmst_int("iWerewolfFightMod", 100);
    return fight >= 100;
}

void talkers_meet(DialogueTalk *talk, const ScriptTarget *who, const LoadedScript *script,
                  bool talked_to)
{
    static char player_cell[96], cell[96];
    const SpeakerRecord *r = talk->speaker->record;
    const char *here = cellview_cell_name();
    snprintf(player_cell, sizeof player_cell, "%s", here ? here : "");
    /* Outside it's the cell they stand in: not the player's, over a border. */
    const char *there =
        who->interior ? who->cell : cellview_exterior_name(who->pos[0], who->pos[1]);
    snprintf(cell, sizeof cell, "%s", there ? there : "");
    s_player.cell = player_cell;
    s_player.outside = cellview_outdoors();
    s_player.weather = 0; /* clear: it's always that, so far */

    const WorldOrder *order = orders_find(who->ref);
    const bool npc = r->flags & SPEAKER_NPC;
    const int feels =
        npc ? derived(talk->speaker, relations_disposition(who->ref, r->disposition)) : 0;
    s_speaker = (DialogueSpeaker){
        .id = who->object,
        .cell = cell,
        .disposition = feels,
        .fight = r->fight,
        .hello = order && order->hello ? order->hello - 1 : r->hello,
        .alarm = r->alarm,
        .flee = r->flee,
        .health = 1.0f, /* nobody's hurt yet */
        .most_health = 1.0f,
        .talked_to = talked_to,
        .sees_player = true, /* awarenessCheck: nobody sneaks yet */
        .aggressive = aggressive(r, who, feels),
        .has_script = script != NULL,
    };
    s_script = script;
    s_locals = who->locals;
    s_world = (DialogueWorld){
        .journal = journal_of,
        .items = carried,
        .dead = none,
        .global = global_value,
        .local = local_value,
        .reaction = reaction,
    };
    talk->player = &s_player;
    talk->now = &s_speaker;
    talk->world = &s_world;
}

/* ---- the words of a text ------------------------------------------------- */

static int player_rank(int faction)
{
    for (int i = 0; i < s_player.faction_count; i++)
        if (s_player.factions[i].faction == faction)
            return s_player.factions[i].rank;
    return -1;
}

static const char *rank_name(const DialogueFaction *f, int rank)
{
    return rank >= 0 && rank < FACTION_RANKS ? s_file->text + f->rank_names[rank] : "";
}

const char *talkers_word(const SpeakerFile *speaker, TalkersWord word)
{
    if (word == WORD_PC_NAME)
        return s_player_name;
    if (word == WORD_PC_RACE)
        return s_player_race;
    if (word == WORD_PC_CLASS)
        return s_player_class;
    if (!speaker || !s_file)
        return "";
    const SpeakerRecord *r = speaker->record;
    if (word == WORD_NAME)
        return speaker->strings + r->name;
    if (word == WORD_RACE)
        return speaker->strings + r->race_name;
    if (word == WORD_CLASS)
        return speaker->strings + r->cls_name;
    const DialogueFaction *f = dialoguefile_faction(s_file, r->faction);
    if (!f)
        return "%"; /* so OpenMW says, of someone in none */
    if (word == WORD_FACTION)
        return s_file->text + f->name;
    if (word == WORD_RANK)
        return r->rank < 0 || r->rank > 9 ? "%" : rank_name(f, r->rank);
    /* Of the speaker's faction, the first for one who isn't in it. */
    int rank = player_rank(r->faction);
    if (word == WORD_PC_RANK)
        rank = rank < 0 ? 0 : rank;
    else
        rank = rank >= 9 ? 9 : rank + 1;
    return rank_name(f, rank);
}
