/*
 * actorsettle.h - creatures put on the ground, as OpenMW puts actors there.
 *
 * OpenMW's Actors::update adjusts each actor's position once, the first
 * time it's within the actors' processing range (7168 units, [Game] actors
 * processing range) after it's put in the scene: World::adjustPosition lifts
 * it 20 above where it is (or above the land, outside), then, unless it
 * flies or swims, traces its collision box down onto what's below
 * (MovementSolver::traceDown, physics/mover.h) within a cell's size. The
 * game places many creatures above the ground (outside, 51 units at the
 * median), so without this they float.
 *
 * The cell files give each placed creature's box (tools/converter/actors.py,
 * .gcl's creatures table), and whether the dead are traced; the living
 * decide by where they are now. Where one lands (or hangs, lifted: its own
 * movement takes it on from there, scene/actors.h) is the world state's move
 * (world/worldstate.h), as a script's SetPos, so it's drawn there and saved;
 * each time its cell loads it's settled again from there, as OpenMW does
 * with each new actor. One with nothing below it, or too many triangles to
 * be sure of its floor, stays where it is. Outside, a creature waits until
 * the cells round it have their models in.
 *
 * Arriving somewhere settles every creature in range at once, as OpenMW
 * does, before the loading screen goes. Wii: in play, as cells come in,
 * Guar settles the nearest first, about 2 ms of them a frame (at least one),
 * where OpenMW settles all of them in one frame (docs/status.md). Memory:
 * the triangles under one creature are in scene/nearby.h's buffer.
 */
#ifndef GUAR_SCENE_ACTORSETTLE_H
#define GUAR_SCENE_ACTORSETTLE_H

#include <gccore.h>

#define ACTORSETTLE_RANGE 7168.0f /* OpenMW's actors processing range */

/* Puts the shown cells' creatures that came within range of the player
 * (their feet) on the ground, those whose cell (and its land) has finished
 * loading. Each frame the world isn't paused, after the world state is
 * applied. */
void actorsettle_update(const guVector *player);

/* All of them at once: as a place finishes loading, behind its loading
 * screen, so none is seen dropping onto the ground. */
void actorsettle_arrive(const guVector *player);

/* Creatures put on the ground since start-up (the anim command). */
u32 actorsettle_count(void);

#endif
