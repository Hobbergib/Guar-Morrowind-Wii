/* A cell's placed objects as the world state has them (world/worldstate.h):
 * disabled and deleted ones hidden, moved ones drawn where they are now.
 * Also finds the object the camera looks at, for debug commands. */
#include <math.h>
#include <string.h>

#include "core/log.h"
#include "scene/actors.h"
#include "scene/cell.h"
#include "scene/celltree.h"
#include "scene/gcl.h"

static WorldRef ref_of(const Cell *c, u32 r)
{
    WorldRef w = { c->ref_ids[r].number, c->ref_ids[r].file };
    return w;
}

/* OpenMW's rotation for a placed object (components/misc/convert.hpp,
 * makeOsgQuat; the converter's rotation_matrix): about -Z, then -Y, then
 * -X. Actors only turn about Z. inverse: OpenMW's inverse order
 * (makeInversedOrderObjectOsgQuat, after SetAngle x, y or z): about -X,
 * then -Y, then -Z. */
void cell_rotation(const f32 rot[3], bool actor, bool inverse, f32 m[3][3])
{
    f32 rx = actor ? 0.0f : rot[0], ry = actor ? 0.0f : rot[1], rz = rot[2];
    f32 ca = cosf(-rx), sa = sinf(-rx);
    f32 cb = cosf(-ry), sb = sinf(-ry);
    f32 cc = cosf(-rz), sc = sinf(-rz);
    if (!inverse) { /* Rx Ry Rz */
        m[0][0] = cb * cc;
        m[0][1] = -cb * sc;
        m[0][2] = sb;
        m[1][0] = ca * sc + sa * sb * cc;
        m[1][1] = ca * cc - sa * sb * sc;
        m[1][2] = -sa * cb;
        m[2][0] = sa * sc - ca * sb * cc;
        m[2][1] = sa * cc + ca * sb * sc;
        m[2][2] = ca * cb;
        return;
    }
    /* Rz Ry Rx */
    m[0][0] = cc * cb;
    m[0][1] = cc * sb * sa - sc * ca;
    m[0][2] = cc * sb * ca + sc * sa;
    m[1][0] = sc * cb;
    m[1][1] = sc * sb * sa + cc * ca;
    m[1][2] = sc * sb * ca - cc * sa;
    m[2][0] = -sb;
    m[2][1] = cb * sa;
    m[2][2] = cb * ca;
}

static f32 matrix_scale(const GclRef *ref)
{
    const f32(*m)[4] = ref->matrix;
    return sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
}

/* A placed object's own scale (XSCL), what GetScale says: a creature's or
 * an NPC's from its entry, as its matrix is that times what drawing adds
 * (scene/gcl.h's GclActor); anything else's is its matrix's. */
static f32 own_scale(const Cell *c, u32 r)
{
    int actor = cell_actor(c, r);
    if (actor >= 0)
        return c->actors[actor].scale;
    f32 s = matrix_scale(&c->file_refs[r]);
    return s > 0.0f ? s : 1.0f;
}

/* The object placed as `placement` says: its matrix, and its sphere moved
 * with it (the model's own sphere worked back out of the original). s0 is
 * the original's own scale; what its matrix has beyond that along each of
 * the model's axes (an NPC's race: its weight sideways, its height upwards;
 * OpenMW's Npc::adjustScale) stays, under the new scale and rotation. A mod
 * may place an actor at a scale of 0 or less: s0 is then what it is. */
static void place(const GclRef *original, f32 s0, bool actor, bool inverse,
                  const WorldPlacement *placement, GclRef *out)
{
    const f32(*m0)[4] = original->matrix;
    f32 d[3] = { original->center[0] - m0[0][3], original->center[1] - m0[1][3],
                 original->center[2] - m0[2][3] };
    f32 size = s0 != 0.0f ? fabsf(s0) : 1.0f;
    f32 local[3]; /* the sphere's center in the model's space */
    f32 shape[3]; /* each of the model's axes' scale, over s0's size */
    for (int k = 0; k < 3; k++) {
        f32 g2 = m0[0][k] * m0[0][k] + m0[1][k] * m0[1][k] + m0[2][k] * m0[2][k];
        if (g2 <= 0.0f) {
            local[k] = 0.0f;
            shape[k] = 1.0f;
            continue;
        }
        local[k] = (m0[0][k] * d[0] + m0[1][k] * d[1] + m0[2][k] * d[2]) / g2;
        shape[k] = sqrtf(g2) / size;
    }

    f32 r[3][3];
    cell_rotation(placement->rot, actor, inverse, r);
    f32 s = placement->scale;
    *out = *original;
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++)
            out->matrix[i][k] = r[i][k] * s * shape[k];
        out->matrix[i][3] = placement->pos[i];
        out->center[i] = out->matrix[i][0] * local[0] + out->matrix[i][1] * local[1] +
                         out->matrix[i][2] * local[2] + placement->pos[i];
    }
    out->radius = original->radius / size * fabsf(s);
}

GclRef *cell_moved_refs(Cell *c, Arena *arena)
{
    if (c->moved_refs)
        return c->moved_refs;
    GclRef *refs = arena_alloc(arena, sizeof(GclRef) * c->ref_count, 32);
    c->moved_solids = arena_alloc(arena, sizeof(CellSolid) * c->ref_count, 4);
    if (!refs || !c->moved_solids) {
        log_warn("cell", "no room in the cell's arena to move its objects");
        return NULL;
    }
    c->moved_refs = refs;
    memcpy(c->moved_refs, c->file_refs, sizeof(GclRef) * c->ref_count);
    c->refs = c->moved_refs;
    return c->moved_refs;
}

/* One object as the world state has it (w: its change, or NULL). */
static void apply_change(Cell *c, u32 r, const WorldChange *w, Arena *arena)
{
    c->ref_hidden[r] = w && (w->flags & (WS_DISABLED | (c->stray ? WS_DELETED : WS_GONE)));
    int actor = cell_actor(c, r);
    if (actor >= 0 && actors_keep(c, (u32)actor, w))
        return; /* it's where it has walked, or was put just now */
    bool moved = w && (w->flags & WS_MOVED);
    if ((moved && !cell_moved_refs(c, arena)) || !c->moved_refs)
        return;
    if (moved)
        place(&c->file_refs[r], own_scale(c, r), c->ref_ids[r].flags & GCL_REF_ACTOR,
              w->flags & WS_INVERSE, &w->placement, &c->moved_refs[r]);
    else
        c->moved_refs[r] = c->file_refs[r];
    if (moved && !(c->ref_ids[r].flags & GCL_REF_NO_COLLISION))
        celltree_moved(c, r);
    if (c->moved_refs[r].radius > c->max_radius)
        c->max_radius = c->moved_refs[r].radius;
}

void cell_apply_world_state(Cell *c, Arena *arena)
{
    u32 generation = worldstate_generation();
    if (!c->header || c->world_generation == generation)
        return;
    /* Usually an object or two since last frame (a script moving something,
     * a door turning, a creature put on the ground): those alone. */
    WorldRef recent[WORLDSTATE_RECENT];
    int changed = worldstate_changed_since(c->world_generation, recent);
    c->world_generation = generation;
    for (int i = 0; i < changed; i++)
        for (u32 r = 0; r < c->ref_count; r++)
            if (c->ref_ids[r].number == recent[i].number && c->ref_ids[r].file == recent[i].file) {
                apply_change(c, r, worldstate_find(recent[i]), arena);
                break;
            }
    if (changed >= 0)
        return;
    bool any = worldstate_count() > 0;
    for (u32 r = 0; r < c->ref_count; r++)
        apply_change(c, r, any ? worldstate_find(ref_of(c, r)) : NULL, arena);
}

const char *cell_ref_info(const Cell *c, u32 r, WorldRef *ref, f32 center[3], f32 *radius)
{
    if (!c->header || r >= c->ref_count)
        return NULL;
    *ref = ref_of(c, r);
    memcpy(center, c->refs[r].center, sizeof(f32) * 3);
    *radius = c->refs[r].radius;
    for (int i = 0; i < c->model_count; i++) {
        const GclModel *m = &c->model_table[i];
        if (r >= m->first_ref && r - m->first_ref < m->ref_count)
            return (const char *)c->file + m->name_offset;
    }
    return "";
}

void cell_ref_placement(const Cell *c, u32 r, WorldPlacement *out)
{
    if (actors_placement(c, r, out))
        return;
    const WorldChange *w = worldstate_find(ref_of(c, r));
    if (w && (w->flags & WS_MOVED)) {
        *out = w->placement;
        return;
    }
    cell_ref_file_placement(c, r, out);
}

void cell_ref_file_placement(const Cell *c, u32 r, WorldPlacement *out)
{
    /* Undo rotation_matrix(): the matrix is Rx(-x) Ry(-y) Rz(-z) times the
     * scale, so m02 = s sin(-y), m12 = -s sin(-x) cos(-y), m22 = s cos(-x)
     * cos(-y), m01 = -s cos(-y) sin(-z), m00 = s cos(-y) cos(-z), with s
     * each column's own (an NPC's are its race's, under its own scale). */
    const GclRef *ref = &c->file_refs[r];
    const f32(*m)[4] = ref->matrix;
    f32 sz = sqrtf(m[0][2] * m[0][2] + m[1][2] * m[1][2] + m[2][2] * m[2][2]);
    f32 sy = sz > 0.0f ? fmaxf(-1.0f, fminf(1.0f, m[0][2] / sz)) : 0.0f;
    out->rot[1] = -asinf(sy);
    out->rot[0] = -atan2f(-m[1][2], m[2][2]);
    out->rot[2] = -atan2f(-m[0][1], m[0][0]);
    for (int k = 0; k < 3; k++)
        out->pos[k] = m[k][3];
    out->scale = own_scale(c, r);
}

bool cell_pick(const Cell *c, const guVector *eye, const guVector *dir, f32 *distance, u32 *out)
{
    bool found = false;
    for (u32 r = 0; c->header && r < c->ref_count; r++) {
        if (c->ref_hidden[r])
            continue;
        const GclRef *ref = &c->refs[r];
        f32 v[3] = { ref->center[0] - eye->x, ref->center[1] - eye->y, ref->center[2] - eye->z };
        f32 along = v[0] * dir->x + v[1] * dir->y + v[2] * dir->z;
        f32 miss2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] - along * along;
        f32 r2 = ref->radius * ref->radius;
        if (along <= 0.0f || miss2 > r2)
            continue; /* behind the eye, or the line passes it by */
        /* Where the line enters the sphere; inside one (a house around the
         * camera), its center counts, so smaller things inside win. */
        f32 enter = along - sqrtf(r2 - miss2);
        f32 d = enter > 0.0f ? enter : along;
        if (!found || d < *distance) {
            *distance = d;
            *out = r;
            found = true;
        }
    }
    return found;
}
