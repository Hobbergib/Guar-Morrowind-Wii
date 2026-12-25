/*
 * scriptai.h - the script functions that tell actors what to do and ask what
 * they're doing, as OpenMW's MWScript extension does them (apps/openmw/
 * mwscript/aiextensions.cpp), and how they take to the player:
 *
 *   AIWander, AITravel, AIFollow,  a new AI package in place of all the actor
 *   AIFollowCell, AIEscort,        had (scene/actors.h's actors_tell), alive
 *   AIEscortCell                   here or in a cell that isn't loaded
 *   GetCurrentAIPackage            the kind it did last: 0 wander, 1 travel,
 *                                  2 escort, 3 follow, -1 none
 *   GetAIPackageDone               1 for the frame after one ended
 *   SetHello                       how near the player comes before the actor
 *                                  greets them (scene/actors.h)
 *
 * Each with an explicit reference too ("caius cosades"->AIWander). Told to
 * an object that isn't an actor, or to the player, they do nothing.
 *
 * Memory: none of its own.
 */
#ifndef GUAR_SCRIPT_SCRIPTAI_H
#define GUAR_SCRIPT_SCRIPTAI_H

void scriptai_init(void);

#endif
