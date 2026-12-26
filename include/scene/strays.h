/*
 * strays.h - the creatures and people away from the cell that placed them
 * (world/away.h), alive where they are. OpenMW moves an object to the cell
 * it's in (World::moveObject); here each is a small cell of its own in a
 * slot after the others (world/cellslots.h), so it's drawn, walked into, run
 * by its script and saved like anyone else, whether its own cell is loaded
 * or not. It has the lights and the water of the cell it stands in.
 *
 * Who becomes one:
 *   - who follows the player through a door, or follows who does, from
 *     within 800 units (ActionTeleport::getFollowers);
 *   - whom a script sends to another cell (PositionCell, Position);
 *   - outside, who has walked into another cell, once their own isn't one of
 *     the active ones any more. Those who only wander over the border, round
 *     a place in their own cell, stay that cell's.
 * When the place one is in isn't active any more, it's only a record until
 * it is; in its own cell again, it's that cell's as before.
 *
 * Memory: the slots' (world/cellslots.h) and the records' (world/away.h);
 * a few hundred bytes of .bss.
 */
#ifndef GUAR_SCENE_STRAYS_H
#define GUAR_SCENE_STRAYS_H

#include <gccore.h>

#include "world/away.h"
#include "world/cellslots.h"
#include "world/worldstate.h"

/* Each frame, once the active cells are what they'll be: who's in them
 * comes to life, and those whose place has gone are put away. */
void strays_update(void);

/* Whether everyone who's in the active cells is alive there: not while
 * their models still load. */
bool strays_ready(void);

/* The player goes through a door, to dest in an interior (its name; NULL:
 * outside): their followers go too. Before the cells change. */
void strays_follow(const char *interior, const guVector *dest);

/* A script puts a creature or NPC somewhere: in an interior (its name; NULL:
 * outside), at p. False, with nothing done: its own cell isn't loaded, it
 * hasn't left it before and the pack hasn't it among those sent from afar
 * (world/farparts.h), or there's no room to remember it. */
bool strays_send(WorldRef ref, const char *interior, const WorldPlacement *p);

/* A slot's cell is going: those of its own who have left it stay where they
 * are. */
void strays_leave(CellSlot *slot);

/* All of them are put away: everything is going. keep: where they are and
 * what they're at is stored first; not when what's stored is about to be
 * replaced. */
void strays_put_away(bool keep);

#endif
