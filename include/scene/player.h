/*
 * player.h - walking the cell page's camera through the world: the
 * triangles near the player each frame (the shown cells' land and placed
 * objects, scene/terrain.h and scene/cell.h), and physics/mover.h moving
 * against them.
 *
 * Speeds are OpenMW's for a fresh character (apps/openmw/mwclass/npc.cpp,
 * with the game's settings fMinWalkSpeed 100, fMaxWalkSpeed 200,
 * fBaseRunMultiplier 1.75, fAthleticsRunBonus 1): Speed 40 walks at 140
 * units a second, and Athletics 5 runs at 252. As in OpenMW, running or
 * walking is a switch (input.always_run, on: no Run button is mapped yet)
 * and the stick's push scales the speed. The player's own stats replace
 * these in Phase 10. The box is the one the pack names (pack/actors.txt,
 * from base_anim.nif, as OpenMW's).
 *
 * Memory: the triangles near the player, 2,048 at most (72 KB, .bss),
 * gathered again each frame.
 */
#ifndef GUAR_SCENE_PLAYER_H
#define GUAR_SCENE_PLAYER_H

#include <gccore.h>

/* Registers input.always_run and reads the player's box from the pack.
 * Call during start-up, before the settings load. */
void player_init(void);

/* Stands the player with their feet at feet (world units), falling until
 * they land. */
void player_place(const guVector *feet);

/* One frame: walks (forward, side: the stick, -1 to 1) with yaw (0 looks
 * along +Y, clockwise) for dt seconds. Writes the feet's new place. False
 * if the player is held: the cell under them hasn't loaded yet, so there's
 * nothing to stand on. */
bool player_walk(f32 forward, f32 side, f32 yaw, f32 dt, guVector *feet);

/* Whether the player fell for 10 seconds with nothing to land on (placed
 * outside a room, or through a hole), and was put back where placed; asks
 * once. The cell page then flies. */
bool player_fell_away(void);

/* Last frame's triangles near the player, and whether they stand on
 * something (for the cell page). */
int player_triangles(void);
bool player_on_ground(void);

#endif
