/*
 * actorwalk.h - one step of a creature's or NPC's walk through the world:
 * the triangles and other actors round it, and physics/mover.h moving its
 * box among them, as the player's (scene/player.c).
 *
 * OpenMW turns a box that isn't square with its creature (scene/gcl.h's
 * GCL_ACTOR_BOX_TURNS). The mover's boxes stay aligned, so for one of those
 * everything round it is turned back instead, about its feet: the walk is
 * the same, up being up either way.
 *
 * Memory: the triangles are in scene/nearby.h's buffer; 64 other actors'
 * boxes, .bss (1.5 KB).
 */
#ifndef GUAR_SCENE_ACTORWALK_H
#define GUAR_SCENE_ACTORWALK_H

#include <gccore.h>

#include "physics/mover.h"
#include "world/cellslots.h"

/* A step of dt seconds of actor i of slot's cell, turned by yaw, at a
 * velocity in the world, units a second: level, or steered where it swims or
 * flies (physics/mover.h's mover_move). player: the player's box stops it. */
void actorwalk_step(Mover *body, const CellSlot *slot, int i, f32 yaw, V3 level, V3 steered, f32 dt,
                    bool player);

/* What the last step cost, for the actors command. */
typedef struct ActorWalkCost {
    u32 gather_us, move_us; /* finding what's round it; moving among that */
    int triangles;
} ActorWalkCost;

const ActorWalkCost *actorwalk_cost(void);

#endif
