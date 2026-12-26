/*
 * actors.h - the creatures and NPCs of the cells round the player, alive:
 * each plays its own animations (scene/character.h) and does what its AI
 * package says (ai/wander.h), walking, swimming or flying by the player's
 * own physics (physics/mover.h). As OpenMW's Actors::update, those within its processing
 * range (7168 units) that their cell has put on the ground.
 *
 * Wii: OpenMW does all of this every frame for everyone. Here an actor
 * thinks (its AI, its animation's time, one step of physics as long as the
 * time since its last) a number of times a second that falls with its
 * distance, those longest overdue first, until the frame's time for it runs
 * out; and it's drawn a little behind, between two thoughts, so that it
 * moves evenly however they fall. The thinking is done while the GPU draws
 * the frame, when the CPU would mostly wait for it. Skeletons are posed
 * before drawing, for those in view: the near ones every frame, others less
 * often, within a budget too. The dead are posed once.
 *
 * Where an actor has walked to is its own until its cell unloads (or the
 * world is saved): then it's the world state's, with the place it wanders
 * from (world/worldstate.h), and what it was at is its order's (world/
 * orders.h).
 *
 * One that leaves its cell for good goes on as a cell of its own
 * (scene/strays.h).
 *
 * Memory: an Actor (about 830 bytes), its packages (88 each), its allowed
 * places and its pose (48 bytes a matrix: 2.6 KB at the median, 20 KB at
 * most) each, in its cell's slot arena (world/cellslots.h); the triangles
 * round the one that walks are scene/nearby.h's.
 */
#ifndef GUAR_SCENE_ACTORS_H
#define GUAR_SCENE_ACTORS_H

#include <gccore.h>

#include "ai/package.h"
#include "scene/cell.h"
#include "world/cellslots.h"

#define ACTORS_RANGE 7168.0f /* OpenMW's actors processing range */

/* Registers the settings and the actors command, and reads the AI's game
 * settings from the pack. During start-up, before the settings load. */
void actors_init(void);

/* Each frame the world isn't paused, dt seconds on: brings the active
 * cells' actors to life as they're put on the ground, and stands each where
 * it's to be drawn. player: their feet. After the world state is applied. */
void actors_update(const guVector *player, f32 dt);

/* Before the cells are drawn: poses the skeletons in view. */
void actors_pose(Mtx view, const Frustum *frustum);

/* While the GPU draws: the thinking, until the frame has gone on for so
 * long (frame_ms, of budget_ms). Does nothing in a frame without
 * actors_update. */
void actors_think(f32 frame_ms, f32 budget_ms);

/* The pose to draw a placed object with (model_draw_posed), or NULL. */
const SkinMtx *actors_pose_of(const Cell *cell, u32 ref);

/* The slot's cell is going: where its actors are goes to the world state.
 * actors_store_all: every cell's, before the world is saved. */
void actors_leave(CellSlot *slot);
void actors_store_all(void);

/* Where a live actor is now (its place, turn and scale); false if the
 * placed object isn't one. */
bool actors_placement(const Cell *cell, u32 ref, WorldPlacement *out);

/* The world state has something for actor i of the cell (NULL: nothing any
 * more): true if it's alive and stays where it walks, as nobody else moved
 * it; if something did, it's put there. */
bool actors_keep(Cell *cell, u32 i, const WorldChange *change);

/* A script tells an actor what to do from now on, wherever it is (OpenMW's
 * AiSequence::stack): remembered (world/orders.h), and done at once by one
 * that's alive here. False: no room to remember it, and it isn't done. */
bool actors_tell(WorldRef actor, const AiPackage *package);

/* A script's SetHello: how near the player comes before it greets them. False:
 * no room to remember it. */
bool actors_set_hello(WorldRef actor, int hello);

/* What scripts ask about it, once a frame: the kind of package it did last
 * (GetCurrentAIPackage; AI_NONE too for one that isn't alive here), and
 * whether one ended since they last asked (GetAIPackageDone; it stays so
 * for one with nothing left to do). */
AiKind actors_ai_kind(WorldRef actor);
bool actors_ai_done(WorldRef actor);

/* The living whose boxes reach into lo..hi, for doors that swing into them:
 * where each box's middle is and half its size; at most max. */
typedef struct ActorBox {
    f32 center[3], half[3];
    Actor *who;
} ActorBox;
int actors_in_box(const f32 lo[3], const f32 hi[3], ActorBox *out, int max);

/* The one whose box the line from there along dir (a unit vector) goes into
 * first, within max: false if none. For whom the player faces. */
typedef struct ActorHit {
    CellSlot *slot;
    u32 ref; /* its placed object */
    f32 distance;
} ActorHit;
bool actors_ray(const f32 from[3], const f32 dir[3], f32 max, ActorHit *out);

/* A door swings into one: it makes way (OpenMW's AiAvoidDoor), and so do
 * those round it. */
void actors_avoid_door(Actor *who, const CellSlot *slot, u32 door);

/* The world state was replaced (loaded): everyone begins anew, where it has
 * them and with what they're told there. */
void actors_resume(void);

/* One in a slot's cell: its place in the cell's table. */
typedef struct ActorAt {
    CellSlot *slot;
    u32 index;
} ActorAt;

/* For scene/strays.h. Whether actor i of an outside cell has left it: it
 * stands in another one (at out), and doesn't wander round a place here. */
bool actors_left_cell(const CellSlot *slot, u32 i, WorldPlacement *out);

/* Actor i isn't here any more: what it's at and where it is are stored, as
 * when its cell goes. */
void actors_stop(CellSlot *slot, u32 i);

/* It goes on as it was then, in the middle of a step, as the only one of
 * another slot's cell. */
void actors_carry(const CellSlot *from, u32 i, CellSlot *to);

/* For scripted runs: what a placed object's actor is playing ("idle",
 * "walkforward"; "" if it isn't alive). */
const char *actors_playing(const Cell *cell, u32 ref);

#endif
