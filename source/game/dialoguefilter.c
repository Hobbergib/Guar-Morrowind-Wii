#include <stdlib.h>
#include <string.h>

#include "game/dialoguefilter.h"

#define REFUSAL "Info Refusal"

static int lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static bool starts_with(const char *text, const char *start)
{
    for (; *start; text++, start++)
        if (lower((unsigned char)*text) != lower((unsigned char)*start))
            return false;
    return true;
}

static bool same_id(const char *a, const char *b)
{
    return starts_with(a, b) && a[strlen(b)] == '\0';
}

/* ---- comparing (SelectWrapper::selectCompare) --------------------------- */

#define COMPARE(how, a, b)     \
    ((how) == 0   ? (a) == (b) \
     : (how) == 1 ? (a) != (b) \
     : (how) == 2 ? (a) > (b)  \
     : (how) == 3 ? (a) >= (b) \
     : (how) == 4 ? (a) < (b)  \
                  : (a) <= (b))

static bool compare_int(const DialogueCondition *c, int value)
{
    const int how = c->comparison & ~CONDITION_FLOAT;
    if (c->comparison & CONDITION_FLOAT)
        return COMPARE(how, (float)value, c->value.f);
    return COMPARE(how, value, c->value.i);
}

static bool compare_float(const DialogueCondition *c, float value)
{
    const int how = c->comparison & ~CONDITION_FLOAT;
    const float against = c->comparison & CONDITION_FLOAT ? c->value.f : (float)c->value.i;
    return COMPARE(how, value, against);
}

/* ---- the player's factions ---------------------------------------------- */

static const DialogueMembership *membership(const DialoguePlayer *p, int faction)
{
    for (int i = 0; i < p->faction_count; i++)
        if (p->factions[i].faction == faction)
            return &p->factions[i];
    return NULL;
}

/* The player's rank in the speaker's faction: -1 outside it. */
static int rank_in(const DialoguePlayer *p, int faction)
{
    const DialogueMembership *m = membership(p, faction);
    return m ? m->rank : -1;
}

/* NpcStats::hasSkillsForRank: the best of the faction's skills is good
 * enough, and so are the next two. */
static bool skills_for(const DialoguePlayer *p, const DialogueFaction *f, const FactionRank *rank)
{
    int best[3] = { -1, -1, -1 }, count = 0;
    for (int i = 0; i < 7; i++) {
        if (f->skills[i] < 0 || f->skills[i] >= 27)
            continue;
        int value = (int)p->base_skills[f->skills[i]];
        count++;
        for (int b = 0; b < 3; b++)
            if (value > best[b]) {
                const int smaller = best[b];
                best[b] = value;
                value = smaller;
            }
    }
    return (count < 1 || best[0] >= rank->primary_skill) &&
           (count < 2 || best[1] >= rank->favoured_skill) &&
           (count < 3 || best[2] >= rank->favoured_skill);
}

/* What the player has of what the speaker's faction asks for its next rank:
 * 1 the skills and attributes, 2 the reputation. */
static int rank_requirement(const DialogueTalk *t, int faction)
{
    const DialogueFaction *f = dialoguefile_faction(t->file, faction);
    if (!f)
        return 0;
    const DialoguePlayer *p = t->player;
    const int rank = rank_in(p, faction);
    if (rank >= FACTION_RANKS - 1)
        return 0;
    const FactionRank *next = &f->ranks[rank + 1];
    const DialogueMembership *m = membership(p, faction);
    int result = 0;
    if (skills_for(p, f, next) && f->attributes[0] < 8 && f->attributes[1] < 8 &&
        p->base_attributes[f->attributes[0]] >= next->attributes[0] &&
        p->base_attributes[f->attributes[1]] >= next->attributes[1])
        result += 1;
    if ((m ? m->reputation : 0) >= next->reputation)
        result += 2;
    return result;
}

static int reaction(const DialogueTalk *t, int faction, int towards)
{
    return t->world->reaction(t->world->of, faction, towards);
}

/* The lowest or highest way the speaker's faction feels about the player's. */
static int extreme_reaction(const DialogueTalk *t, int faction, bool lowest)
{
    int value = 0;
    for (int i = 0; i < t->player->faction_count; i++) {
        const int r = reaction(t, faction, t->player->factions[i].faction);
        if (lowest ? r < value : r > value)
            value = r;
    }
    return value;
}

/* ---- what a line asks (Filter::testSelectStruct) ------------------------ */

static bool local_fits(const DialogueTalk *t, const DialogueCondition *c, const char *name)
{
    if (!t->now->has_script)
        return false;
    DialogueValue value = { 0 };
    switch (t->world->local(t->world->of, name, &value)) {
    case 's':
    case 'l': return compare_int(c, value.i);
    case 'f': return compare_float(c, value.f);
    default: return false; /* its script has no such variable */
    }
}

static int percent(float now, float most)
{
    return most > 0.0f ? (int)(now / most * 100.0f) : 0;
}

static bool fits(const DialogueTalk *t, const DialogueCondition *c)
{
    const DialoguePlayer *p = t->player;
    const DialogueSpeaker *s = t->now;
    const SpeakerRecord *r = t->speaker->record;
    const DialogueWorld *w = t->world;
    const bool npc = r->flags & SPEAKER_NPC;
    const bool in_faction = r->faction != DIALOGUE_ANY;
    const char *name = dialoguefile_name(t->file, c->variable);
    const int ask = c->function;
    if (ask >= ASK_PC_BLOCK && ask <= ASK_PC_HAND_TO_HAND)
        return compare_int(c, (int)p->skills[ask - ASK_PC_BLOCK]);
    if (ask >= ASK_PC_INTELLIGENCE && ask <= ASK_PC_LUCK)
        return compare_int(c, (int)p->attributes[ask - ASK_PC_INTELLIGENCE + 1]);
    switch ((DialogueFunction)ask) {
    case ASK_JOURNAL: return compare_int(c, w->journal(w->of, name));
    case ASK_ITEM: return compare_int(c, w->items(w->of, name));
    case ASK_DEAD: return compare_int(c, w->dead(w->of, name));
    case ASK_GLOBAL: {
        float value = 0.0f;
        return !w->global(w->of, name, &value) || compare_float(c, value);
    }
    case ASK_LOCAL: return local_fits(t, c, name);
    case ASK_NOT_LOCAL: return !local_fits(t, c, name);

    /* Outside a choice nothing that asks for an answer fits. */
    case ASK_CHOICE: return t->choice != -1 && compare_int(c, t->choice);
    case ASK_TALKED_TO_PC: return compare_int(c, s->talked_to);

    /* These don't compare: they say what the speaker mustn't be. */
    case ASK_NOT_ID: return !same_id(s->id, name);
    case ASK_NOT_FACTION: return r->faction != c->variable;
    case ASK_NOT_CLASS: return !npc || r->cls != c->variable;
    case ASK_NOT_RACE: return !npc || r->race != c->variable;
    case ASK_NOT_CELL: return !starts_with(s->cell, name);

    case ASK_FIGHT: return compare_int(c, s->fight);
    case ASK_HELLO: return compare_int(c, s->hello);
    case ASK_ALARM: return compare_int(c, s->alarm);
    case ASK_FLEE: return compare_int(c, s->flee);
    case ASK_LEVEL: return compare_int(c, r->level);
    case ASK_REPUTATION: return compare_int(c, npc ? r->reputation : 0);
    case ASK_HEALTH_PERCENT: return compare_int(c, percent(s->health, s->most_health));
    case ASK_FRIEND_HIT: return compare_int(c, s->friendly_hits > 4 ? 4 : s->friendly_hits);
    case ASK_CREATURE_TARGET: return compare_int(c, s->target);
    case ASK_ALARMED: return compare_int(c, s->alarmed);
    case ASK_DETECTED: return compare_int(c, s->sees_player);
    case ASK_ATTACKED: return compare_int(c, s->attacked);
    case ASK_SHOULD_ATTACK: return compare_int(c, s->aggressive);
    case ASK_WEREWOLF: return compare_int(c, npc && s->werewolf);

    case ASK_PC_LEVEL: return compare_int(c, p->level);
    case ASK_PC_REPUTATION: return compare_int(c, p->reputation);
    case ASK_PC_HEALTH_PERCENT: return compare_int(c, percent(p->health, p->most_health));
    case ASK_PC_HEALTH: return compare_float(c, p->health);
    case ASK_PC_MAGICKA: return compare_float(c, p->magicka);
    case ASK_PC_FATIGUE: return compare_float(c, p->fatigue);
    case ASK_PC_STRENGTH: return compare_int(c, (int)p->attributes[0]);
    case ASK_PC_SEX: return compare_int(c, p->female);
    case ASK_PC_CLOTHING_VALUE: return compare_int(c, p->clothing_value);
    case ASK_PC_CRIME_LEVEL: return compare_int(c, p->bounty);
    case ASK_PC_WEREWOLF_KILLS: return compare_int(c, p->werewolf_kills);
    case ASK_PC_COMMON_DISEASE: return compare_int(c, p->common_disease);
    case ASK_PC_BLIGHT_DISEASE: return compare_int(c, p->blight_disease);
    case ASK_PC_CORPRUS: return compare_int(c, p->corprus);
    case ASK_PC_VAMPIRE: return compare_int(c, p->vampire);
    case ASK_WEATHER: return p->outside && compare_int(c, p->weather); /* none inside */

    case ASK_SAME_SEX:
        return compare_int(c, npc && p->female == ((r->flags & SPEAKER_FEMALE) != 0));
    case ASK_SAME_RACE: return compare_int(c, npc && r->race == p->race);
    case ASK_SAME_FACTION: return compare_int(c, in_faction && membership(p, r->faction));
    case ASK_PC_EXPELLED: {
        const DialogueMembership *m = in_faction ? membership(p, r->faction) : NULL;
        return compare_int(c, m && m->expelled);
    }
    case ASK_RANK_REQUIREMENT:
        return compare_int(c, in_faction ? rank_requirement(t, r->faction) : 0);
    case ASK_FACTION_RANK_DIFFERENCE:
        return compare_int(c, in_faction ? rank_in(p, r->faction) - r->rank : 0);
    case ASK_FACTION_REACTION_LOWEST:
    case ASK_FACTION_REACTION_HIGHEST:
        return compare_int(
            c,
            in_faction ? extreme_reaction(t, r->faction, ask == ASK_FACTION_REACTION_LOWEST) : 0);
    default: return true;
    }
}

/* ---- who says a line ----------------------------------------------------- */

/* Filter::testActor: what the speaker is. A creature only has the lines that
 * name it, whatever else those ask of a person. */
static bool fits_speaker(const SpeakerRecord *r, const DialogueLine *l)
{
    if (!(r->flags & SPEAKER_NPC))
        return true;
    if (l->race != DIALOGUE_ANY && l->race != r->race)
        return false;
    if (l->cls != DIALOGUE_ANY && l->cls != r->cls)
        return false;
    if (l->faction == DIALOGUE_NO_FACTION) {
        if (r->faction != DIALOGUE_ANY)
            return false;
    } else {
        if (l->faction != DIALOGUE_ANY && l->faction != r->faction)
            return false;
        if ((l->faction != DIALOGUE_ANY || l->rank != -1) && r->rank < l->rank)
            return false;
    }
    return l->sex != (r->flags & SPEAKER_FEMALE ? 0 : 1);
}

/* Filter::testPlayer: whom it's said to, and where. */
static bool fits_player(const DialogueTalk *t, const DialogueLine *l)
{
    if (l->player_faction != DIALOGUE_ANY || l->player_rank != -1) {
        /* A rank without a faction is one in the speaker's. */
        const int faction =
            l->player_faction != DIALOGUE_ANY ? l->player_faction : t->speaker->record->faction;
        const DialogueMembership *m = membership(t->player, faction);
        if (!m || m->rank < l->player_rank)
            return false;
    }
    return l->cell == DIALOGUE_ANY ||
           starts_with(t->player->cell, dialoguefile_name(t->file, l->cell));
}

static bool fits_line(const DialogueTalk *t, const DialogueLine *l,
                      const DialogueCondition *conditions)
{
    if (!fits_speaker(t->speaker->record, l) || !fits_player(t, l))
        return false;
    for (int i = 0; i < l->conditions; i++)
        if (!fits(t, &conditions[l->first_condition + i]))
            return false;
    return true;
}

/* Filter::testDisposition. For what refuses a service it's the other way
 * round, but 0 always fits. */
static bool liked(const DialogueTalk *t, const DialogueLine *l, bool invert)
{
    if (!(t->speaker->record->flags & SPEAKER_NPC))
        return true;
    if (invert)
        return l->disposition == 0 || t->now->disposition < l->disposition;
    return t->now->disposition >= l->disposition;
}

/* The speaker's own lines on a topic: the first, and how many. */
static const DialogueLine *own_lines(const SpeakerFile *s, int topic, int *count)
{
    int low = 0, high = s->record->lines;
    while (low < high) {
        const int middle = (low + high) / 2;
        if (s->lines[middle].topic < topic)
            low = middle + 1;
        else
            high = middle;
    }
    int end = low;
    while (end < s->record->lines && s->lines[end].topic == topic)
        end++;
    *count = end - low;
    return s->lines + low;
}

const DialogueLine *dialoguefilter_find(const DialogueTalk *t, int topic, bool invert,
                                        bool *refused)
{
    *refused = false;
    if (topic < 0 || topic >= t->file->topic_count)
        return NULL;
    /* Everyone's lines and the speaker's own, in the topic's order. */
    const DialogueTopic *of = &t->file->topics[topic];
    const DialogueLine *all = t->file->lines + of->first;
    int own_count, all_count = t->speaker->record->flags & SPEAKER_NPC ? of->count : 0;
    const DialogueLine *own = own_lines(t->speaker, topic, &own_count);
    while (own_count > 0 || all_count > 0) {
        const bool mine = own_count > 0 && (all_count == 0 || own->order < all->order);
        const DialogueLine *l = mine ? own++ : all++;
        if (mine)
            own_count--;
        else
            all_count--;
        if (!fits_line(t, l, mine ? t->speaker->conditions : t->file->conditions))
            continue;
        if (liked(t, l, invert))
            return l;
        *refused = true;
    }
    return NULL;
}

DialogueFound dialoguefilter_search(const DialogueTalk *t, int topic, bool refusal, bool invert)
{
    bool refused, again;
    const DialogueLine *line = dialoguefilter_find(t, topic, invert, &refused);
    if (line || !refused || !refusal)
        return (DialogueFound){ line, topic };
    topic = dialoguefile_topic(t->file, REFUSAL);
    return (DialogueFound){ dialoguefilter_find(t, topic, invert, &again), topic };
}

/* ---- disposition --------------------------------------------------------- */

int dialoguefilter_disposition(const DialogueTalk *t, int base, bool weapon_drawn, float charm,
                               const DispositionSettings *s, bool clamp)
{
    const DialoguePlayer *p = t->player;
    const SpeakerRecord *r = t->speaker->record;
    float x = (float)base;
    if (r->race == p->race)
        x += s->race;
    x += s->personality_mult * (p->attributes[6] - s->personality_base);

    float feels = 0.0f;
    int rank = 0;
    if (r->faction != DIALOGUE_ANY) {
        const DialogueMembership *m = membership(p, r->faction);
        if (m) {
            if (!m->expelled) {
                feels = (float)reaction(t, r->faction, r->faction); /* towards itself, yes */
                rank = m->rank;
            }
        } else {
            for (int i = 0; i < p->faction_count; i++) {
                if (p->factions[i].expelled)
                    continue;
                const int one = reaction(t, r->faction, p->factions[i].faction);
                if (i == 0 || (float)one < feels) {
                    feels = (float)one;
                    rank = p->factions[i].rank;
                }
            }
        }
    }
    x += (s->rank_mult * (float)rank + s->rank_base) * s->faction * feels;
    x -= s->crime * (float)p->bounty;
    if (p->common_disease || p->blight_disease)
        x += s->disease;
    if (weapon_drawn)
        x += s->weapon_drawn;
    x += charm;
    const int all = (int)x;
    return !clamp ? all : all < 0 ? 0 : all > 100 ? 100 : all;
}
