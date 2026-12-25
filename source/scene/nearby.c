#include "scene/cell.h"
#include "scene/nearby.h"
#include "scene/terrain.h"
#include "world/cellslots.h"

static PhysTri s_buffer[NEARBY_BUFFER];

PhysTri *nearby_buffer(void)
{
    return s_buffer;
}

/* The triangles up to out->count, from the shape before's end, are this
 * shape's. With no room for it they keep the next one's middle: only how
 * ties round changes. */
static void end_shape(PhysTris *out, PhysShape *shapes, V3 center)
{
    int before = out->shape_count ? shapes[out->shape_count - 1].end : 0;
    if (out->count > before && out->shape_count < NEARBY_SHAPES)
        shapes[out->shape_count++] = (PhysShape){ out->count, center };
}

void nearby_triangles(const f32 lo[3], const f32 hi[3], V3 origin, PhysTri *list, int max,
                      PhysShape shapes[NEARBY_SHAPES], PhysTris *out)
{
    const f32 from[3] = { origin.x, origin.y, origin.z };
    const V3 middle = { 0.0f, 0.0f, 0.0f }; /* the objects' corners are already in the world */
    *out = (PhysTris){ list, 0, origin, shapes, 0 };
    for (int i = 0; i < cellslots_count() && out->count < max; i++) {
        const CellSlot *s = cellslots_slot(i);
        if (s->state != SLOT_SHOWN)
            continue;
        if (s->terrain_ok) {
            out->count += terrain_collect_collision(&s->terrain, lo, hi, from, list + out->count,
                                                    max - out->count);
            end_shape(out, shapes, terrain_shape_center(&s->terrain));
        }
        if (s->cell_ok) {
            out->count +=
                cell_collect_collision(&s->cell, lo, hi, from, list + out->count, max - out->count);
            end_shape(out, shapes, middle);
        }
    }
}
