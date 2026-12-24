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
#include "world/cellslots.h"

typedef struct ActorWorld {
    const CellSlot *slot; /* its cell's */
    int self;             /* the actor, in its cell's table */
} ActorWorld;

/* The questions, answered for the actor ctx (an ActorWorld) says; the rest
 * of world (its numbers and random numbers) is the caller's. */
void actorworld_answer(AiWorld *world, ActorWorld *ctx);

/* An actor whose feet are at at, and whose drawn box is so high (half), is
 * in the cell's water deep enough to swim (World::isSwimming; swim_height:
 * fSwimHeightScale). */
bool actorworld_swims(const Cell *cell, f32 z, f32 half_height, f32 swim_height);

#endif
