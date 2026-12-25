/*
 * actorstate.h - a live actor's state, shared by the modules that run it:
 * scene/actors.h (when each thinks, how they move and are drawn) and
 * scene/actorai.h (what they do). Everyone else asks actors.h.
 */
#ifndef GUAR_SCENE_ACTORSTATE_H
#define GUAR_SCENE_ACTORSTATE_H

#include <gccore.h>

#include "ai/sequence.h"
#include "physics/mover.h"
#include "scene/assets.h"
#include "scene/cell.h"
#include "scene/character.h"
#include "scene/gcl.h"
#include "scene/model.h"
#include "world/worldstate.h"

/* How an actor was after a thought: what's drawn is between two of these. */
typedef struct Snap {
    double at; /* s_now when it was */
    V3 feet;
    f32 yaw;
    f32 time, speed; /* in its group, and how fast it plays */
    u8 group;        /* an AnimGroupId */
    bool looped;     /* it went round since the one before */
} Snap;

struct Actor {
    const GclActor *entry;
    AssetId model_id;
    CharacterKind kind;
    V3 home;       /* where it began: its first wandering package is about there */
    V3 stood;      /* the last place it had the ground under it, or needed none */
    f32 size[3];   /* its matrix's scale along each of its axes */
    f32 middle[3]; /* its sphere's middle from its feet, not turned */
    f32 radius;
    f32 half_height; /* of its drawn box, for swimming */
    bool alive;      /* else it lies in its death */
    bool started;    /* on the ground, and thinking */
    bool thinks;     /* it can move, and does what its packages say */
    bool in_view;    /* when it was last drawn */
    bool stays;      /* it has no box, or fell where there is no floor: it stays where it is */
    bool put;        /* it was put where it is, and its body hasn't had a step since */
    u16 envelopes;
    u8 pose_age;          /* frames since it was posed; 0xFF: never */
    u8 hello;             /* its Hello setting: from how near it greets the player */
    u16 took;             /* its last thought (microseconds) */
    WorldPlacement known; /* where the world state (or its cell) has it */
    Mover body;
    V3 sway; /* what its idle has moved it since its body last did */
    f32 yaw;
    f32 pitch; /* how far down it looks: where it goes, swimming or flying */
    Character character;
    AiSequence ai;
    double last;   /* when it thought last */
    u32 done_at;   /* the frame an AI package of its ended in */
    u32 told_at;   /* the frame a script gave it one it hasn't begun, or 0 */
    f32 every;     /* how far apart its thoughts have been, lately */
    f32 behind;    /* how far behind it's drawn */
    f32 lit;       /* seconds until its lights are looked at again */
    Snap snaps[3]; /* the last first */
    SkinMtx *pose; /* its envelopes, or NULL: no room */
};
/* The animations it plays, or NULL while they aren't in. */
static inline const AnimSet *actor_set(const Actor *a)
{
    const Model *m = assets_model(a->model_id);
    return m ? assets_animset(m->set_id) : NULL;
}

/* What it moves by: on two legs, walking, swimming, flying. */
static inline u16 actor_abilities(const Actor *a)
{
    return a->entry->flags &
           (GCL_ACTOR_BIPED | GCL_ACTOR_WALKS | GCL_ACTOR_SWIMS | GCL_ACTOR_FLIES);
}

static inline const char *actor_id(const Cell *c, const Actor *a)
{
    return c->ref_names ? cell_string(c, c->ref_names[a->entry->ref].name) : "an actor";
}

/* Its placed object. */
static inline WorldRef actor_ref(const Cell *c, const Actor *a)
{
    const GclRefId *id = &c->ref_ids[a->entry->ref];
    return (WorldRef){ id->number, id->file };
}

#endif
