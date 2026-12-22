/*
 * normalmtx.h - the matrix that turns a placed model's normals, for the
 * GPU's lights. GX uses normals as the matrix leaves them, without making
 * them unit length again, so the placing matrix's scale has to come out.
 *
 * A model scaled unevenly (an NPC: its race's weight sideways, its height
 * upwards) also needs its normals tilted the other way: OpenMW's shaders
 * use the inverse transpose (gl_NormalMatrix), then make each unit length.
 * Here each of the matrix's columns is divided by its length twice, which
 * is the inverse transpose of a turn times a scale along each axis, and all
 * are multiplied by the columns' mean length, which keeps the normals close
 * to unit length (within a fifth for the game's races).
 *
 * Plain C with no libogc dependency, so it's tested on a PC.
 */
#ifndef GUAR_SCENE_NORMALMTX_H
#define GUAR_SCENE_NORMALMTX_H

/* placed: a turn times a scale along each axis, and where it stands. */
void normal_matrix(const float placed[3][4], float out[3][4]);

#endif
