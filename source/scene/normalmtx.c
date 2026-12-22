#include <math.h>

#include "scene/normalmtx.h"

#define EVEN 1e-4f /* columns this close (squared, relative) are one scale */

void normal_matrix(const float placed[3][4], float out[3][4])
{
    float len2[3];
    for (int k = 0; k < 3; k++)
        len2[k] =
            placed[0][k] * placed[0][k] + placed[1][k] * placed[1][k] + placed[2][k] * placed[2][k];
    float by[3];
    if (fabsf(len2[1] - len2[0]) <= EVEN * len2[0] && fabsf(len2[2] - len2[0]) <= EVEN * len2[0]) {
        /* Nearly everything placed: one scale, one square root. */
        by[0] = by[1] = by[2] = len2[0] > 1e-12f ? 1.0f / sqrtf(len2[0]) : 1.0f;
    } else {
        float mean = (sqrtf(len2[0]) + sqrtf(len2[1]) + sqrtf(len2[2])) / 3.0f;
        for (int k = 0; k < 3; k++)
            by[k] = len2[k] > 1e-12f ? mean / len2[k] : 1.0f;
    }
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            out[i][k] = placed[i][k] * by[k];
        out[i][3] = 0.0f;
    }
}
