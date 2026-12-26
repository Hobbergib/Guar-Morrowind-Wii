#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/gamedata.h"
#include "core/log.h"
#include "scene/actorai.h"
#include "scene/actors.h"
#include "scene/cellpart.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "scene/strays.h"
#include "script/localscripts.h"
#include "world/farparts.h"
#include "world/worldsave.h"

#define CELL_SIZE    8192.0f
#define FOLLOW_REACH 800.0f /* ActionTeleport::getFollowers */

/* Those alive. */
typedef struct Stray {
    CellSlot *slot;
    AwayActor *who;
    bool sent; /* somewhere else since: where it is here doesn't count */
} Stray;

static Stray s_strays[CELLSLOTS_STRAYS];
static int s_count;

static AwayPlace outside_at(f32 x, f32 y)
{
    return (AwayPlace){ .x = (int16_t)floorf(x / CELL_SIZE), .y = (int16_t)floorf(y / CELL_SIZE) };
}

static AwayPlace inside(const char *name)
{
    AwayPlace p = { .inside = true };
    snprintf(p.name, sizeof p.name, "%s", name);
    return p;
}

static AwayPlace place_of(const CellSlot *s)
{
    return s->interior ? inside(s->label) : (AwayPlace){ .x = (int16_t)s->x, .y = (int16_t)s->y };
}

static const char *name_of(const AwayPlace *p)
{
    static char s_name[32];
    if (p->inside)
        return p->name;
    snprintf(s_name, sizeof s_name, "Exterior %d, %d", p->x, p->y); /* as the slots' */
    return s_name;
}

/* Whether a place is one of the active cells; in: its cell, or NULL if
 * there's nothing there but land or sea. */
static bool active(const AwayPlace *p, CellSlot **in)
{
    CellSlot *s = p->inside ? cellview_shown_interior() : cellslots_find_exterior(p->x, p->y);
    *in = s && s->cell_ok ? s : NULL;
    if (p->inside)
        return *in && strcasecmp(s->label, p->name) == 0;
    return cellview_shows_exterior(p->x, p->y);
}

static Stray *stray_of(const AwayActor *who)
{
    for (int k = 0; k < s_count; k++)
        if (s_strays[k].who == who)
            return &s_strays[k];
    return NULL;
}

/* Its own cell has it again. */
static void go_home(AwayActor *who)
{
    worldstate_set_flags(who->ref, WS_ELSEWHERE, false);
    away_remove(who);
}

/* It's only a record again, or its cell's. */
static void put_away(int k, bool keep)
{
    const Stray s = s_strays[k];
    if (keep && !s.sent && s.slot->state == SLOT_SHOWN)
        actors_leave(s.slot);
    cell_release(&s.slot->cell);
    cellslots_give_back(s.slot);
    s_strays[k] = s_strays[--s_count];
    if (keep && away_same_place(&s.who->home, &s.who->at))
        go_home(s.who);
}

/* What it has of the cell it stands in: its name, its lights and its water. */
static void belong(const Stray *s, const CellSlot *in)
{
    const AwayPlace *at = &s->who->at;
    CellSlot *slot = s->slot;
    Cell *c = &slot->cell;
    if (in) { /* scripts move the water */
        c->has_water = in->cell.has_water;
        c->water = in->cell.water;
    }
    if (slot->label[0] && slot->x == at->x && slot->y == at->y)
        return;
    slot->interior = at->inside;
    slot->x = at->x;
    slot->y = at->y;
    snprintf(slot->label, sizeof slot->label, "%s", name_of(at));
    c->lit_by = in ? &in->cell : NULL;
    if (c->moved_refs)
        cell_light(c, &c->moved_refs[0]);
}

/* Alive once its model is in. */
static void show(const Stray *s)
{
    CellSlot *slot = s->slot;
    if (!cell_assets_complete(&slot->cell))
        return;
    cell_count_failures(&slot->cell);
    slot->state = SLOT_SHOWN;
    cell_apply_world_state(&slot->cell, &slot->arena);
    log_info("strays", "%s is in %s", slot->pack_name, slot->label);
}

/* A record from a save can be older than the pack: it has to be one actor
 * still, whose model (named after its looks) the pack has. */
static bool usable(const Cell *c)
{
    const int m = c->ref_count == 1 && c->actor_count == 1 ? cell_ref_model(c, 0) : -1;
    const char *model = m >= 0 ? cell_string(c, c->model_table[m].name_offset) : NULL;
    return model && gamedata_size(model) > 0;
}

/* Someone whose place is active gets a slot there: NULL if none is free. */
static Stray *bring(AwayActor *who, const CellSlot *in)
{
    static bool s_warned;
    CellSlot *slot = cellslots_take();
    if (!slot) {
        if (!s_warned)
            log_warn("strays", "more than %d away from their own cells here: some are missing",
                     CELLSLOTS_STRAYS);
        s_warned = true;
        return NULL;
    }
    cellpart_set_interior(who->file, who->at.inside);
    const bool open =
        cell_open(&slot->cell, name_of(&who->home), who->file, who->size, &slot->arena);
    if (!open || !usable(&slot->cell)) {
        /* Its own cell has it, as it placed it. */
        cell_release(&slot->cell);
        cellslots_give_back(slot);
        worldstate_unmove(who->ref);
        go_home(who);
        return NULL;
    }
    const Cell *c = &slot->cell;
    slot->cell.stray = slot->cell_ok = true;
    snprintf(slot->pack_name, sizeof slot->pack_name, "%s",
             c->ref_names ? cell_string(c, c->ref_names[0].name) : "someone");
    slot->label[0] = '\0';
    Stray *s = &s_strays[s_count++];
    *s = (Stray){ slot, who, false };
    belong(s, in);
    show(s);
    return s;
}

/* The record of actor i of the slot's cell, made if it has none yet; NULL:
 * no room. */
static AwayActor *record(const CellSlot *slot, u32 i)
{
    const Cell *c = &slot->cell;
    const GclRefId *id = &c->ref_ids[c->actors[i].ref];
    const WorldRef ref = { id->number, id->file };
    AwayActor *who = away_find(ref);
    if (who)
        return who;
    who = away_add(ref);
    if (who) {
        who->home = place_of(slot);
        who->size = cellpart_write(c, i, who->file, sizeof who->file);
    }
    if (who && who->size)
        return who;
    static bool s_warned; /* it may be tried every frame */
    if (!s_warned)
        log_warn("strays", "no room to remember %s away from %s (%u are): they stay there",
                 c->ref_names ? cell_string(c, c->ref_names[c->actors[i].ref].name) : "someone",
                 slot->label, (unsigned)away_count());
    s_warned = true;
    if (who)
        away_remove(who);
    return NULL;
}

/* Actor i of the slot's cell is at another place from now on, at p. */
static bool send(CellSlot *slot, u32 i, const AwayPlace *to, const WorldPlacement *p)
{
    const Cell *c = &slot->cell;
    const GclRefId *id = &c->ref_ids[c->actors[i].ref];
    const WorldRef ref = { id->number, id->file };
    const AwayPlace own = place_of(slot);
    if (!c->stray && away_same_place(&own, to)) /* it never left */
        return worldsave_check(worldstate_move(ref, p), "move someone");
    AwayActor *who = record(slot, i);
    if (!who || !worldsave_check(worldstate_move(ref, p), "move someone to another cell"))
        return false;
    actors_stop(slot, i);
    worldstate_move(ref, p); /* over where it stopped: never full */
    worldstate_set_flags(ref, WS_ELSEWHERE, true);
    who->at = *to;
    Stray *s = stray_of(who);
    if (s)
        s->sent = true;
    return true;
}

/* Those of an outside cell that isn't active, or is going (all), who have
 * left it: the ones in an active cell go on there. */
static void take_leavers(CellSlot *slot, bool all)
{
    Cell *c = &slot->cell;
    for (u32 i = 0; i < c->actor_count; i++) {
        WorldPlacement p;
        CellSlot *in;
        if (!actors_left_cell(slot, i, &p))
            continue;
        const AwayPlace at = outside_at(p.pos[0], p.pos[1]);
        const bool here = active(&at, &in);
        if ((!here && !all) || !send(slot, i, &at, &p))
            continue;
        c->ref_hidden[c->actors[i].ref] = 1; /* till the world state says so */
        const Stray *s = here ? bring(away_find((WorldRef){ c->ref_ids[c->actors[i].ref].number,
                                                            c->ref_ids[c->actors[i].ref].file }),
                                      in)
                              : NULL;
        if (s && s->slot->state == SLOT_SHOWN)
            actors_carry(slot, i, s->slot);
    }
}

void strays_leave(CellSlot *slot)
{
    if (slot->cell_ok && !slot->cell.stray && !slot->interior)
        take_leavers(slot, true);
}

void strays_update(void)
{
    CellSlot *in;
    for (int k = s_count - 1; k >= 0; k--) {
        Stray *s = &s_strays[k];
        WorldPlacement p;
        if (!s->sent && !s->who->at.inside && s->slot->state == SLOT_SHOWN &&
            actors_placement(&s->slot->cell, 0, &p))
            s->who->at = outside_at(p.pos[0], p.pos[1]);
        if (s->sent || !active(&s->who->at, &in)) {
            put_away(k, true);
            continue;
        }
        belong(s, in);
        if (s->slot->state != SLOT_SHOWN)
            show(s);
    }
    for (int k = 0; k < CELLSLOTS_CELLS; k++) {
        CellSlot *slot = cellslots_slot(k);
        if (slot->state == SLOT_SHOWN && slot->cell_ok && !slot->interior &&
            !cellview_shows_exterior(slot->x, slot->y))
            take_leavers(slot, false);
    }
    for (AwayActor *who = away_next(NULL); who; who = away_next(who))
        if (!stray_of(who) && active(&who->at, &in))
            bring(who, in);
}

bool strays_ready(void)
{
    for (int k = 0; k < s_count; k++)
        if (s_strays[k].slot->state != SLOT_SHOWN)
            return false;
    return true;
}

void strays_follow(const char *interior, const guVector *dest)
{
    ActorAt followers[CELLSLOTS_STRAYS];
    const int n = actorai_followers(followers, CELLSLOTS_STRAYS);
    const AwayPlace to = interior ? inside(interior) : outside_at(dest->x, dest->y);
    guVector player;
    cellview_player_position(&player);
    for (int k = 0; k < n; k++) {
        CellSlot *slot = followers[k].slot;
        const u32 r = slot->cell.actors[followers[k].index].ref;
        WorldPlacement p;
        if (!actors_placement(&slot->cell, r, &p) ||
            (interior && !slot->interior &&
             localscripts_variable(&slot->cell, r, "stayoutside") == 1))
            continue;
        const f32 x = p.pos[0] - player.x, y = p.pos[1] - player.y, z = p.pos[2] - player.z;
        if (x * x + y * y + z * z > FOLLOW_REACH * FOLLOW_REACH)
            continue;
        p.pos[0] = dest->x;
        p.pos[1] = dest->y;
        p.pos[2] = dest->z;
        send(slot, followers[k].index, &to, &p);
    }
}

/* Where it's loaded: alive as a stray, or in its own cell. */
static bool find_loaded(WorldRef ref, ActorAt *out)
{
    const AwayActor *who = away_find(ref);
    const Stray *s = who ? stray_of(who) : NULL;
    if (who) {
        *out = (ActorAt){ s ? s->slot : NULL, 0 };
        return s != NULL;
    }
    for (int k = 0; k < CELLSLOTS_CELLS; k++) {
        CellSlot *slot = cellslots_slot(k);
        const Cell *c = &slot->cell;
        for (u32 i = 0; slot->state == SLOT_SHOWN && slot->cell_ok && i < c->actor_count; i++) {
            const GclRefId *id = &c->ref_ids[c->actors[i].ref];
            if (id->number != ref.number || id->file != ref.file)
                continue;
            *out = (ActorAt){ slot, i };
            return true;
        }
    }
    return false;
}

/* The record of someone whose own cell isn't loaded, by what the pack has of
 * them (world/farparts.h); NULL: it hasn't them, or there's no room. */
static AwayActor *from_afar(WorldRef ref, const WorldPlacement *p)
{
    AwayActor *who = away_add(ref);
    if (!who)
        return NULL;
    if (farparts_fill(ref, who) &&
        worldsave_check(worldstate_move(ref, p), "move someone to another cell")) {
        worldstate_set_flags(ref, WS_ELSEWHERE, true); /* the change is there: never full */
        return who;
    }
    away_remove(who);
    return NULL;
}

bool strays_send(WorldRef ref, const char *interior, const WorldPlacement *p)
{
    const AwayPlace to = interior ? inside(interior) : outside_at(p->pos[0], p->pos[1]);
    ActorAt at;
    if (find_loaded(ref, &at))
        return send(at.slot, at.index, &to, p);
    AwayActor *who = away_find(ref);
    if (!who)
        who = from_afar(ref, p);
    if (!who)
        return false;
    worldstate_move(ref, p); /* it has a change: never full */
    who->at = to;
    if (away_same_place(&who->home, &who->at))
        go_home(who);
    return true;
}

void strays_put_away(bool keep)
{
    while (s_count)
        put_away(s_count - 1, keep);
}
