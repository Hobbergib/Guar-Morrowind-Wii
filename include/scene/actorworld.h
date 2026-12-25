/*
 * actorworld.h - what an actor's AI asks about the world (ai/pathwalk.h's
 * AiWorld), answered from the shown cells: whether something is in the way,
 * a closed door near, another actor on a spot, water under it.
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
    const CellSlot *slot; /* its cell's */
    int self;             /* the actor, in its cell's table */
} ActorWorld;

/* The questions, answered for the actor ctx (an ActorWorld) says; the rest
 * of world (its numbers and random numbers) is the caller's. */
void actorworld_answer(AiWorld *world, ActorWorld *ctx);

/* Half the height an actor swims by at a reference's scale: its box's,
 * with the race's height for an NPC (getRenderingHalfExtents). */
f32 actorworld_half_height(const Cell *cell, const GclActor *actor, f32 scale);

/* With its feet at z it's in the cell's water deep enough to swim
 * (World::isSwimming): with fSwimHeightScale of its height under. */
bool actorworld_swims(const Cell *cell, f32 z, f32 half_height);
/* The cell's water as it is now (scripts move it), for its body. */
void actorworld_water(const Cell *cell, f32 half_height, Mover *body);
/* fSwimHeightScale, from the pack. */
void actorworld_set_swim_height(f32 scale);

#endif
