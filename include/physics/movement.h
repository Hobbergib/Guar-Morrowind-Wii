/*
 * movement.h - how fast an actor moves and jumps, from the stick: OpenMW's
 * formulas (apps/openmw/mwclass/npc.cpp getWalkSpeed, getRunSpeed, getJump;
 * mwclass/actor.cpp getCurrentSpeed; mwmechanics/character.cpp, the part of
 * CharacterController::update that turns input into movement), with the
 * game settings (GMSTs) they use. physics/mover.h then moves the body.
 *
 * Left out until there's a character to read them from (Phase 10):
 * encumbrance (none), fatigue (full), sneaking, swimming, levitation, magic
 * effects, werewolves.
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_PHYSICS_MOVEMENT_H
#define GUAR_PHYSICS_MOVEMENT_H

#include <stdbool.h>

#include "physics/sweep.h"

/* The game settings (GMSTs) these formulas use. */
typedef struct MoveSettings {
    float min_walk_speed, max_walk_speed;       /* fMinWalkSpeed, fMaxWalkSpeed */
    float base_run_multiplier;                  /* fBaseRunMultiplier */
    float athletics_run_bonus;                  /* fAthleticsRunBonus */
    float jump_acrobatics_base;                 /* fJumpAcrobaticsBase */
    float jump_acro_multiplier;                 /* fJumpAcroMultiplier */
    float jump_encumbrance_base;                /* fJumpEncumbranceBase */
    float jump_encumbrance_multiplier;          /* fJumpEncumbranceMultiplier */
    float jump_run_multiplier;                  /* fJumpRunMultiplier */
    float jump_move_base, jump_move_multiplier; /* fJumpMoveBase, fJumpMoveMult */
    float fatigue_base, fatigue_multiplier;     /* fFatigueBase, fFatigueMult */
} MoveSettings;

/* The stats they use. */
typedef struct MoveStats {
    float speed;     /* the attribute */
    float athletics; /* skills */
    float acrobatics;
} MoveStats;

/* Morrowind.esm's values. */
void movement_defaults(MoveSettings *settings);

/* Sets the setting with this GMST name (as the game spells it); false if
 * it isn't one of these. */
bool movement_set(MoveSettings *settings, const char *name, float value);

/* Units a second: walking, running, and straight up when jumping. */
float movement_walk_speed(const MoveSettings *settings, const MoveStats *stats);
float movement_run_speed(const MoveSettings *settings, const MoveStats *stats);
float movement_jump_speed(const MoveSettings *settings, const MoveStats *stats, bool running);

/* What the stick moves the actor by, in units a second, for mover_move():
 * forward and side are the stick (-1 to 1; how far it's pushed scales the
 * speed), yaw where the actor faces (0 is +Y, clockwise). Strafing (side
 * more than twice forward) is three quarters as fast. In the air the stick
 * only steers a little (it adds to what the jump carries); on the ground,
 * jump starts a jump (z above 0), straight up when standing still. */
V3 movement_velocity(const MoveSettings *settings, const MoveStats *stats, float forward,
                     float side, float yaw, bool running, bool on_ground, bool jump);

#endif
