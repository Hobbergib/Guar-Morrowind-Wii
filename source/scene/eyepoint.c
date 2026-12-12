#include <math.h>

#include "scene/eyepoint.h"

void eyepoint_offset(const EyePoint *e, float yaw, float pitch, float out[3])
{
    /* OpenMW turns the neck by Quat(rot[0] x 0.75, (-1, 0, 0)), rot[0]
     * being the pitch with down positive: about the sideways axis, so the
     * head goes forward and down looking down. */
    float a = -pitch * EYEPOINT_NECK_TURN;
    float c = cosf(a), s = sinf(a);
    float dy = e->head[1] - e->neck[1], dz = e->head[2] - e->neck[2];
    float x = e->head[0];
    float y = e->neck[1] + dy * c + dz * s;
    float z = e->neck[2] - dy * s + dz * c;
    /* Then the body's facing: forward is (sin yaw, cos yaw), right is
     * (cos yaw, -sin yaw). */
    float sy = sinf(yaw), cy = cosf(yaw);
    out[0] = cy * x + sy * y;
    out[1] = -sy * x + cy * y;
    out[2] = z;
}
