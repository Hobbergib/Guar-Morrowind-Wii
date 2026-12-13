#include <stdio.h>
#include <stdlib.h>

#include "core/console.h"
#include "core/log.h"
#include "scene/cellpick.h"
#include "scene/cellview.h"
#include "world/cellslots.h"
#include "world/worldsave.h"

static bool s_has_picked;
static WorldRef s_picked; /* stays after it's disabled, so "enable" finds it */
static char s_picked_label[200];

typedef struct Picked {
    CellSlot *slot;
    u32 index;
} Picked;

/* The shown object nearest along the camera's view. */
static bool pick(Picked *out)
{
    guVector eye, forward;
    cellview_camera(&eye, &forward);
    f32 best = 0.0f;
    bool found = false;
    for (int i = 0; i < cellslots_count(); i++) {
        CellSlot *s = cellslots_slot(i);
        f32 d;
        u32 r;
        if (s->state != SLOT_SHOWN || !s->cell_ok || !cell_pick(&s->cell, &eye, &forward, &d, &r))
            continue;
        if (!found || d < best) {
            best = d;
            out->slot = s;
            out->index = r;
            found = true;
        }
    }
    if (!found) {
        console_print("Nothing in view to pick");
        return false;
    }
    f32 center[3], radius;
    const char *model = cell_ref_info(&out->slot->cell, out->index, &s_picked, center, &radius);
    s_has_picked = true;
    snprintf(s_picked_label, sizeof s_picked_label, "%s (file %u, number %u) in %s",
             model ? model : "?", (unsigned)s_picked.file, (unsigned)s_picked.number,
             out->slot->label);
    console_printf("Picked %s, %.0f units away", s_picked_label, best);
    log_info("world", "picked %s, %.0f away, sphere at %.1f %.1f %.1f radius %.1f", s_picked_label,
             best, center[0], center[1], center[2], radius);
    return true;
}

bool cellpick_selected(WorldRef *ref)
{
    *ref = s_picked;
    return s_has_picked;
}

static bool last_picked(const char *command)
{
    if (!s_has_picked)
        console_printf("%s: pick an object first (look at it and type pick)", command);
    return s_has_picked;
}

static void cmd_pick(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    Picked p;
    pick(&p);
}

static void cmd_disable(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    Picked p;
    if (!pick(&p))
        return;
    if (worldsave_check(worldstate_set_flags(s_picked, WS_DISABLED, true), "disable it"))
        log_info("world", "disabled %s", s_picked_label);
}

static void cmd_enable(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!last_picked("enable"))
        return;
    /* WS_ELSEWHERE stays: a script moved it to another cell, which
     * enabling it doesn't undo. */
    worldstate_set_flags(s_picked, WS_DISABLED | WS_DELETED, false);
    console_printf("Enabled %s", s_picked_label);
    log_info("world", "enabled %s", s_picked_label);
}

static void cmd_nudge(int argc, char **argv)
{
    if (argc < 4) {
        console_print("nudge <x> <y> <z>: move the object in view by that much (units)");
        return;
    }
    Picked p;
    if (!pick(&p))
        return;
    WorldPlacement where;
    cell_ref_placement(&p.slot->cell, p.index, &where);
    for (int k = 0; k < 3; k++)
        where.pos[k] += (f32)atof(argv[k + 1]);
    if (worldsave_check(worldstate_move(s_picked, &where), "move it"))
        log_info("world", "moved %s to %.1f %.1f %.1f (turned %.4f %.4f %.4f, scale %.3f)",
                 s_picked_label, where.pos[0], where.pos[1], where.pos[2], where.rot[0],
                 where.rot[1], where.rot[2], where.scale);
}

static void cmd_unmove(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (!last_picked("unmove"))
        return;
    worldstate_unmove(s_picked);
    console_printf("Put back %s", s_picked_label);
    log_info("world", "put back %s", s_picked_label);
}

void cellpick_init(void)
{
    console_add_command("pick", "pick              name the object in the middle of the view",
                        cmd_pick);
    console_add_command("disable", "disable           hide the object in view (world state)",
                        cmd_disable);
    console_add_command("enable", "enable            show the last picked object again",
                        cmd_enable);
    console_add_command("nudge", "nudge <x> <y> <z> move the object in view (world state)",
                        cmd_nudge);
    console_add_command("unmove", "unmove            put the last picked object back", cmd_unmove);
}
