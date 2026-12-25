/*
 * actorworld.h - what an actor's AI asks about the world (ai/pathwalk.h's
 * AiWorld), answered from the shown cells: whether something is in the way,
 * a closed door near (and opening it), another actor on a spot, water under
 * it. Who the others are is scene/actorai.h's.
 *
 * Memory: none of its own; land is read a few triangles at a time (.bss,
 * 2 KB).
 */
#ifndef GUAR_SCENE_ACTORWORLD_H
#define GUAR_SCENE_ACTORWORLD_H

#include <gccore.h>

#include "ai/pathwalk.h"
#include "physics/mover.h"
#include "world/cellslots.h"

typedef struct ActorWorld {
    CellSlot *slot; /* its cell's */
    int self;       /* the actor, in its cell's table */
    CellSlot *in;   /* the cell it's in now, whose path grid, doors and water it goes by */
} ActorWorld;

/* The questions, answered for the actor ctx (an ActorWorld) says; the rest
 * of world (its numbers, its random numbers, who the others are) is the
 * caller's. */
void actorworld_answer(AiWorld *world, ActorWorld *ctx);

/* The shown cell a place is in, for an actor of slot's: slot itself if
 * that's an interior, or none is shown there. */
CellSlot *actorworld_cell_at(CellSlot *slot, V3 at);

/* Nothing placed, no door and no land is between two places. */
bool actorworld_clear(V3 from, V3 to);

/* Half the height an actor swims by at a reference's scale: its box's,
 * with the race's height for an NPC (getRenderingHalfExtents). */
f32 actorworld_half_height(const Cell *cell, const GclActor *actor, f32 scale);

/* With its feet at z it's in the cell's water deep enough to swim
 * (World::isSwimming): with fSwimHeightScale of its height under. */
bool actorworld_swims(const Cell *cell, f32 z, f32 half_height);
/* The cell's water as it is now (scripts move it), for its body. */
void actorworld_water(const Cell *cell, f32 half_height, Mover *body);
/* fSwimHeightScale, and iMaxActivateDist, from the pack. */
void actorworld_set_swim_height(f32 scale);
void actorworld_set_reach(f32 distance);

#endif
