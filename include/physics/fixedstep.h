/*
 * fixedstep.h - how many physics steps a frame runs, as OpenMW's physics
 * does (apps/openmw/mwphysics/physicssystem.cpp, mtphysics.cpp): steps of
 * a 60th of a second, as many as the time that has built up holds, so how
 * the player moves doesn't depend on the frame rate; the player is drawn
 * between where the last step began and where it ended, by the time left
 * over (interpolateMovements).
 *
 * As OpenMW's calculateStepConfig: while physics is cheap, up to 10 steps a
 * frame (as many as the steps' measured cost allows); while it costs nearly
 * a step's time, one; and when the steps the frame would need are more than
 * that, a few longer steps instead, up to now. Until steps have been timed,
 * one a frame (BudgetMeasurement starts at a whole step's time).
 *
 * Plain C with no libogc dependency, tested on a PC
 * (tests/host/test_fixedstep.c). Memory: the caller's FixedStep.
 */
#ifndef GUAR_PHYSICS_FIXEDSTEP_H
#define GUAR_PHYSICS_FIXEDSTEP_H

#define FIXEDSTEP_DT (1.0f / 60.0f) /* OpenMW's physics framerate, 60 */

typedef struct FixedStep {
    float accum;       /* PhysicsSystem::mTimeAccum: time not yet stepped */
    float step_dt;     /* the last frame's step length */
    float history[4];  /* BudgetMeasurement: seconds the last 4 frames' steps took */
    unsigned count[4]; /* and how many steps each was */
    unsigned cursor;
} FixedStep;

void fixedstep_init(FixedStep *f);

/* Adds a frame's seconds; returns how many steps to run now, each
 * *step_dt long (taken off what's built up). */
unsigned fixedstep_begin(FixedStep *f, float frame_seconds, float *step_dt);

/* How long this frame's steps took (when there were any). */
void fixedstep_took(FixedStep *f, float seconds, unsigned steps);

/* How far from where the last step began to where it ended to draw the
 * player: 0 to 1. */
float fixedstep_blend(const FixedStep *f);

#endif
