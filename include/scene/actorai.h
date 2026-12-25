/*
 * actorai.h - what a live actor does: its AI packages in order (ai/
 * sequence.h), from its cell's file, and whom they're about: the player, or
 * another live actor by its ID, as OpenMW's searchPtr finds the first; and
 * who follows whom (Actors::getActorsFollowingByIndex).
 *
 * Memory: an actor's tasks (100 bytes a package) and the places it wanders
 * between, in its cell's slot arena.
 */
#ifndef GUAR_SCENE_ACTORAI_H
#define GUAR_SCENE_ACTORAI_H

#include <gccore.h>

#include "core/dice.h"
#include "scene/actors.h"
#include "scene/actorstate.h"
#include "world/cellslots.h"

/* A game setting from the pack (pack/actors.txt), if it's one of the AI's. */
void actorai_set(const char *name, f32 value);

/* Each frame: where the player's feet are, and how fast time passes. */
void actorai_frame(const guVector *player);

/* Gives an actor, standing at home, what it has to do: what a script told it
 * last (world/orders.h), else its record's packages, from where it had got
 * to. actorai_begin: the first time, taking the memory. */
void actorai_begin(Actor *actor, CellSlot *slot, Dice *dice);
void actorai_resume(Actor *actor, const CellSlot *slot, Dice *dice);

/* Its cell is going, or the world is saved: how far it is, for then. False:
 * no room to remember it. */
bool actorai_keep(const Actor *actor, const Cell *cell);

/* One thought, dt seconds after the last: ask is how it moves, and it looks
 * up or down (actor->pitch). far: out of the AI's range of the player. */
void actorai_think(Actor *actor, CellSlot *slot, bool far, f32 dt, Dice *dice, CharacterAsk *ask);

/* It makes way for a door of slot's that swings into it. */
void actorai_avoid(Actor *actor, const CellSlot *slot, u32 door);

/* The live actors who follow the player, and those who follow them, as
 * OpenMW's getActorsFollowing: into out, at most max. */
int actorai_followers(ActorAt *out, int max);

/* Whether it's on its way somewhere, which it is however far the player. */
bool actorai_travels(const Actor *actor);

/* A slot's cell is going: nobody else's way is over its path grid. */
void actorai_leave(const CellSlot *slot);

/* What it's doing, in a word ("idles", "follows"), for the actors command. */
const char *actorai_doing(const Actor *actor);

#endif
