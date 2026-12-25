#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "core/log.h"
#include "scene/cell.h"
#include "scene/cellview.h"
#include "scene/strays.h"
#include "script/opcodes.h"
#include "script/scriptmove.h"
#include "script/scriptops.h"
#include "script/scriptrun.h"
#include "world/worldsave.h"

#define DEG_TO_RAD ((float)M_PI / 180.0f) /* osg::DegreesToRadians */

/* Misc::normalizeAngle: into -pi..pi. */
static float normalize_angle(float angle)
{
    double turns = angle / (2.0 * M_PI) + 0.5;
    return (float)((turns - floor(turns) - 0.5) * 2.0 * M_PI);
}

static bool inverse_order(const ScriptTarget *t)
{
    const WorldChange *change = worldstate_find(t->ref);
    return change && (change->flags & WS_INVERSE);
}

/* The run's own copy of its target, if it's this object, follows it: a
 * GetPos after SetPos in the same script sees the new place, as OpenMW's
 * updatePtr. */
static void follow(ScriptRuntime *rt, const ScriptTarget *t)
{
    ScriptTarget *self = scriptrun_target(rt);
    if (!self->has_ref || self->is_player || self->ref.number != t->ref.number ||
        self->ref.file != t->ref.file)
        return;
    memcpy(self->pos, t->pos, sizeof t->pos);
    memcpy(self->rot, t->rot, sizeof t->rot);
    self->scale = t->scale;
}

/* An actor goes to a cell, an interior (its name) or outside (NULL), to
 * where t now says: true if it's there from now on (scene/strays.h). */
static bool send(ScriptRuntime *rt, ScriptTarget *t, const char *interior)
{
    WorldPlacement p;
    memcpy(p.pos, t->pos, sizeof p.pos);
    memcpy(p.rot, t->rot, sizeof p.rot);
    p.scale = t->scale;
    if (!strays_send(t->ref, interior, &p))
        return false;
    follow(rt, t);
    return true;
}

/* An object (not the player) placed as t now says: the world state's move.
 * order: -1 keeps how it was turned; 1 the inverse order World::
 * rotateObject turns objects in by default ("needed for MW
 * compatibility"); 0 the usual one (SetAngle u, v, w, and the cells' own).
 * elsewhere: it went to another cell. */
static void place(ScriptRuntime *rt, ScriptTarget *t, int order, bool elsewhere)
{
    WorldPlacement p;
    memcpy(p.pos, t->pos, sizeof p.pos);
    memcpy(p.rot, t->rot, sizeof p.rot);
    p.scale = t->scale;
    if (!worldsave_check(worldstate_move(t->ref, &p), "move it"))
        return;
    if (order >= 0)
        worldstate_set_flags(t->ref, WS_INVERSE, order == 1); /* the change is there: never full */
    if (elsewhere)
        worldstate_set_flags(t->ref, WS_ELSEWHERE, true);
    follow(rt, t);
}

/* World::rotateObject: actors keep x within a quarter turn and y and z
 * within half a turn; the player turns the view. */
static void turn(ScriptRuntime *rt, ScriptTarget *t, const float rot[3], int order)
{
    float r[3] = { rot[0], rot[1], rot[2] };
    if (t->actor) {
        r[0] = fmaxf(-(float)M_PI_2, fminf(r[0], (float)M_PI_2));
        r[1] = normalize_angle(r[1]);
        r[2] = normalize_angle(r[2]);
    }
    if (t->is_player) {
        cellview_turn_player(-r[0], r[2]); /* the player's x is the view's pitch, negated */
        return;
    }
    memcpy(t->rot, r, sizeof r);
    place(rt, t, order, false);
}

/* Moves an object or the player to t->pos (World::moveObject within its
 * cell: objects don't cross cells yet). */
static void move_to(ScriptRuntime *rt, ScriptTarget *t, const float pos[3])
{
    memcpy(t->pos, pos, sizeof t->pos);
    if (t->is_player) {
        guVector feet = { pos[0], pos[1], pos[2] };
        cellview_move_player(&feet);
        return;
    }
    place(rt, t, -1, false);
}

static int axis_index(const char *axis)
{
    /* OpenMW compares the whole string: "x", "y" or "z" */
    return strcmp(axis, "x") == 0   ? 0
           : strcmp(axis, "y") == 0 ? 1
           : strcmp(axis, "z") == 0 ? 2
                                    : -1;
}

/* SetPos: one coordinate; an actor outside isn't put under the land. */
static void set_pos(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const char *axis = scriptops_pop_string(rt);
    float value = scriptops_pop_float(rt);
    if (rt->failed)
        return;
    int i = axis_index(axis);
    if (i < 0)
        return;
    float pos[3] = { t.pos[0], t.pos[1], t.pos[2] };
    float land;
    if (i == 2 && t.actor && !t.interior && cellview_land_height(t.pos[0], t.pos[1], &land) &&
        value < land)
        value = land;
    pos[i] = value;
    move_to(rt, &t, pos);
}

/* SetAngle: x, y and z turn in the inverse order (as Morrowind's SetAngle
 * does), u, v and w in the usual one (the editor's). */
static void set_angle(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const char *axis = scriptops_pop_string(rt);
    float angle = scriptops_pop_float(rt) * DEG_TO_RAD;
    if (rt->failed)
        return;
    static const char *const k_axes[6] = { "x", "y", "z", "u", "v", "w" };
    for (int a = 0; a < 6; a++) {
        if (strcmp(axis, k_axes[a]) != 0)
            continue;
        float rot[3] = { t.rot[0], t.rot[1], t.rot[2] };
        rot[a % 3] = angle;
        turn(rt, &t, rot, a < 3 ? 1 : 0);
        return;
    }
}

/* Rotate: so many degrees a second about one axis (the player: always z). */
static void rotate(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const char *axis = scriptops_pop_string(rt);
    float amount = scriptops_pop_float(rt) * scriptops_frame_seconds() * DEG_TO_RAD;
    if (rt->failed)
        return;
    float rot[3] = { t.rot[0], t.rot[1], t.rot[2] };
    int i = t.is_player ? 2 : axis_index(axis);
    if (i >= 0)
        rot[i] += amount;
    turn(rt, &t, rot, 1);
}

/* Move (along its own axes, as it's turned) and MoveWorld: so many units a
 * second. Moving actors standing on it (elevators) comes with actors. */
static void move(ScriptRuntime *rt, ScriptGetRef get, bool own_axes)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    const char *axis = scriptops_pop_string(rt);
    float amount = scriptops_pop_float(rt) * scriptops_frame_seconds();
    if (rt->failed)
        return;
    int i = axis_index(axis);
    if (i < 0)
        return;
    float change[3] = { 0.0f, 0.0f, 0.0f };
    change[i] = amount;
    float diff[3] = { change[0], change[1], change[2] };
    if (own_axes) {
        /* OpenMW: "disabled objects can't be Move-d" (no scene node) */
        const WorldChange *w = t.is_player ? NULL : worldstate_find(t.ref);
        if (w && (w->flags & WS_DISABLED))
            return;
        float m[3][3];
        cell_rotation(t.rot, t.actor, inverse_order(&t), m);
        for (int k = 0; k < 3; k++)
            diff[k] = m[k][0] * change[0] + m[k][1] * change[1] + m[k][2] * change[2];
    }
    float pos[3] = { t.pos[0] + diff[0], t.pos[1] + diff[1], t.pos[2] + diff[2] };
    move_to(rt, &t, pos);
}

/* Position and PositionCell's x, y, z and turn, in the stack's order. */
static bool pop_position(ScriptRuntime *rt, float pos[3], float *z_rot)
{
    for (int k = 0; k < 3; k++)
        pos[k] = scriptops_pop_float(rt);
    *z_rot = scriptops_pop_float(rt);
    return !rt->failed;
}

/* The turn about z they arrive with: degrees for the player; for anything
 * else converted twice, replicating Morrowind's bug as OpenMW does. */
static float arriving_turn(const ScriptTarget *t, float z_rot)
{
    return t->is_player ? z_rot * DEG_TO_RAD : z_rot * DEG_TO_RAD * DEG_TO_RAD;
}

/* Position: the player goes outside to the exterior there; anything else
 * moves within its cell, but an actor goes outside too if that exterior is
 * round the player (World::moveObject's moveToActive). */
static void position(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    float pos[3], z_rot;
    if (!pop_position(rt, pos, &z_rot))
        return;
    float yaw = arriving_turn(&t, z_rot);
    if (t.is_player) {
        guVector feet = { pos[0], pos[1], pos[2] };
        if (!cellview_teleport(NULL, &feet, yaw))
            scriptops_report(rt, "Position: that exterior isn't in the pack");
        return;
    }
    memcpy(t.pos, pos, sizeof t.pos);
    if (t.actor && (!t.interior || cellview_shows_exterior((int)floorf(pos[0] / 8192.0f),
                                                           (int)floorf(pos[1] / 8192.0f)))) {
        const float before = t.rot[2];
        t.rot[2] = normalize_angle(yaw);
        if (send(rt, &t, NULL))
            return;
        t.rot[2] = before;
    }
    float rot[3] = { t.rot[0], t.rot[1], yaw };
    turn(rt, &t, rot, 1);
}

/* PositionCell: into the cell named (an interior, or else outside). */
static void position_cell(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    float pos[3], z_rot;
    if (!pop_position(rt, pos, &z_rot))
        return;
    const char *cell = scriptops_pop_string(rt);
    if (rt->failed)
        return;
    float yaw = arriving_turn(&t, z_rot);
    bool interior = cellview_has_interior(cell);
    if (t.is_player) {
        /* A name that isn't an interior is outside (an exterior's name, or
         * one OpenMW doesn't know: it moves the player outside too) */
        guVector feet = { pos[0], pos[1], pos[2] };
        if (!cellview_teleport(interior ? cell : NULL, &feet, yaw))
            scriptops_report(rt, "PositionCell: that place isn't in the pack");
        return;
    }
    /* Within its own cell, or gone to another (objects don't cross yet) */
    bool same = interior ? t.interior && t.cell && strcasecmp(t.cell, cell) == 0 : !t.interior;
    memcpy(t.pos, pos, sizeof t.pos);
    t.rot[2] = yaw;
    if (t.actor)
        t.rot[2] = normalize_angle(yaw);
    if (t.actor && (!same || !interior) && send(rt, &t, interior ? cell : NULL))
        return;
    place(rt, &t, 1, !same);
    if (!same)
        log_info("script", "%s goes to %s: not drawn there yet", t.object,
                 interior ? cell : "outside");
}

/* SetAtStart: turned and placed as its cell placed it. */
static void set_at_start(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    if (t.is_player)
        return; /* the player's reference has no cell's placement (Guar's) */
    memcpy(t.pos, t.start_pos, sizeof t.pos);
    turn(rt, &t, t.start_rot, 1);
}

static void get_scale(ScriptRuntime *rt, ScriptGetRef get)
{
    ScriptTarget t;
    if (get(rt, &t, true))
        scriptvm_push_float(rt, t.scale);
}

/* World::scaleObject (nothing if the scale is the same). */
static void scale(ScriptRuntime *rt, ScriptGetRef get, bool add)
{
    ScriptTarget t;
    if (!get(rt, &t, true))
        return;
    float value = scriptops_pop_float(rt);
    if (rt->failed)
        return;
    float s = add ? t.scale + value : value;
    if (t.is_player || s == t.scale)
        return; /* scaling the player: not yet */
    t.scale = s;
    place(rt, &t, -1, false);
}

#define IMPLICIT_AND_EXPLICIT(name, body)                             \
    static void op_##name(ScriptRuntime *rt, uint32_t arg)            \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_implicit;                        \
        body;                                                         \
    }                                                                 \
    static void op_##name##_explicit(ScriptRuntime *rt, uint32_t arg) \
    {                                                                 \
        (void)arg;                                                    \
        ScriptGetRef get = scriptops_explicit;                        \
        body;                                                         \
    }

IMPLICIT_AND_EXPLICIT(set_pos, set_pos(rt, get))
IMPLICIT_AND_EXPLICIT(set_angle, set_angle(rt, get))
IMPLICIT_AND_EXPLICIT(rotate, rotate(rt, get))
IMPLICIT_AND_EXPLICIT(move, move(rt, get, true))
IMPLICIT_AND_EXPLICIT(move_world, move(rt, get, false))
IMPLICIT_AND_EXPLICIT(position, position(rt, get))
IMPLICIT_AND_EXPLICIT(position_cell, position_cell(rt, get))
IMPLICIT_AND_EXPLICIT(set_at_start, set_at_start(rt, get))
IMPLICIT_AND_EXPLICIT(get_scale, get_scale(rt, get))
IMPLICIT_AND_EXPLICIT(set_scale, scale(rt, get, false))
IMPLICIT_AND_EXPLICIT(mod_scale, scale(rt, get, true))

void scriptmove_init(void)
{
    static const struct {
        uint32_t opcode;
        ScriptOpcode run;
    } k_ops[] = {
        { OP_SET_POS, op_set_pos },
        { OP_SET_POS_EXPLICIT, op_set_pos_explicit },
        { OP_SET_ANGLE, op_set_angle },
        { OP_SET_ANGLE_EXPLICIT, op_set_angle_explicit },
        { OP_ROTATE, op_rotate },
        { OP_ROTATE_EXPLICIT, op_rotate_explicit },
        { OP_MOVE, op_move },
        { OP_MOVE_EXPLICIT, op_move_explicit },
        { OP_MOVE_WORLD, op_move_world },
        { OP_MOVE_WORLD_EXPLICIT, op_move_world_explicit },
        { OP_POSITION, op_position },
        { OP_POSITION_EXPLICIT, op_position_explicit },
        { OP_POSITION_CELL, op_position_cell },
        { OP_POSITION_CELL_EXPLICIT, op_position_cell_explicit },
        { OP_SET_AT_START, op_set_at_start },
        { OP_SET_AT_START_EXPLICIT, op_set_at_start_explicit },
        { OP_GET_SCALE, op_get_scale },
        { OP_GET_SCALE_EXPLICIT, op_get_scale_explicit },
        { OP_SET_SCALE, op_set_scale },
        { OP_SET_SCALE_EXPLICIT, op_set_scale_explicit },
        { OP_MOD_SCALE, op_mod_scale },
        { OP_MOD_SCALE_EXPLICIT, op_mod_scale_explicit },
    };
    for (size_t i = 0; i < sizeof k_ops / sizeof k_ops[0]; i++)
        if (!scriptvm_add(5, k_ops[i].opcode, k_ops[i].run))
            log_error("script", "couldn't add opcode 0x%x", (unsigned)k_ops[i].opcode);
}
