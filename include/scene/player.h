/*
 * player.h - walking the cell page's camera through the world: the
 * triangles near the player each frame (the shown cells' land and placed
 * objects, scene/terrain.h and scene/cell.h), and physics/mover.h moving
 * against them.
 *
 * Speeds and jumps are OpenMW's (physics/movement.h), with the game's
 * settings from the pack and a fresh character's stats (Speed 40,
 * Athletics 5, Acrobatics 5: walks 140 units a second, runs 252, jumps 289
 * up) until the player has a character (Phase 10). As in OpenMW, running
 * or walking is a switch (input.always_run, on: no Run button is mapped
 * yet) and the stick's push scales the speed. The box is the one the pack
 * names (pack/actors.txt, from base_anim.nif, as OpenMW's), and so is the
 * first-person eye (scene/eyepoint.h: the first-person skeleton's head).
 *
 * Memory: the triangles near the player, 2,048 at most (72 KB, .bss),
 * gathered again each frame.
 */
#ifndef GUAR_SCENE_PLAYER_H
#define GUAR_SCENE_PLAYER_H

#include <gccore.h>

/* Registers input.always_run and reads the player's box and the game's
 * movement settings from the pack.
 * Call during start-up, before the settings load. */
void player_init(void);

/* Stands the player with their feet at feet (world units), falling until
 * they land; with settle, put on what's below at once, as OpenMW places
 * actors when they arrive somewhere (20 above, then traced down up to a
 * cell's size: World::adjustPosition). */
void player_place(const guVector *feet, bool settle);

/* One frame: walks (forward, side: the stick, -1 to 1) with yaw (0 looks
 * along +Y, clockwise) for dt seconds, jumping if jump (pressed this frame)
 * and on the ground. Writes the feet's new place. False
 * if the player is held: the cell under them hasn't loaded yet, so there's
 * nothing to stand on. */
bool player_walk(f32 forward, f32 side, f32 yaw, f32 dt, bool jump, guVector *feet);

/* Whether the player fell for 10 seconds with nothing to land on (placed
 * outside a room, or through a hole), and was put back where placed; asks
 * once. The cell page then flies. */
bool player_fell_away(void);

/* For finding holes in the floor: logs what collides under at (the land,
 * and each placed object's triangles, with their models and heights), down
 * to 2048 below. Returns how many things it found. Falling for a second logs
 * this for where the player last stood. */
int player_log_below(const guVector *at);

/* Last frame's triangles near the player, and whether they stand on
 * something (for the cell page). */
int player_triangles(void);
bool player_on_ground(void);

/* The player's box: its center (world units) and half sizes. */
void player_box(guVector *center, guVector *half);

/* From the feet to the first-person eye, facing yaw and looking pitch
 * (scene/eyepoint.h); 110 straight up if the pack doesn't say. */
void player_eye_offset(f32 yaw, f32 pitch, guVector *offset);

/* How fast the stick moved the player last frame, in units a second (for
 * head bobbing). */
f32 player_speed(void);

#endif
