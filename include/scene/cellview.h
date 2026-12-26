/*
 * cellview.h - a page for flying through the world (Phases 3 and 4).
 *
 * Shows cells from the pack (guarconv pack build) with a free-fly camera:
 *   stick, or the D-pad                         move (forward, back, sideways)
 *   C-stick, right stick, or pointing at edges   look around
 *   R / L (GameCube), 2 / 1 (Wii Remote)         up / down
 *   hold A                                       move faster
 * Outside, the 3x3 of exterior cells around the camera streams in and out
 * as it moves (world/cellslots.h); inside, one interior is loaded.
 * Console commands: coc "<cell name>" goes to an interior (the first whose
 * name contains the text if none matches exactly), coe <x> <y> to an
 * exterior cell, and cells <text> lists interiors. It starts in the Census
 * and Excise Office in Seyda Neen.
 *
 * Debug settings: render.terrain and render.objects (on) draw the land and
 * the placed objects.
 *
 * Memory: cells live in the cell slots (world/cellslots.h), their models
 * and textures in the shared asset cache (scene/assets.h).
 */
#ifndef GUAR_SCENE_CELLVIEW_H
#define GUAR_SCENE_CELLVIEW_H

#include <stddef.h>

#include <gctypes.h>

#include "core/arena.h"
#include "scene/cell.h"

/* Call after gamedata_init() and logfile_init_threads(). */
void cellview_init(void);
/* Goes to where the game starts (the game.start setting): call once the
 * settings file is read. */
void cellview_start(void);

/* True when the pack has cells. */
bool cellview_has_cells(void);

const Arena *cellview_arena(void);

/* Handles input and loads the wanted cell; call once per frame while the
 * page is shown, before drawing. */
void cellview_update(void);

/* Draws the cell; call before draw2d_begin(). */
void cellview_draw_3d(void);

/* Draws the cell's name, statistics, and the controls. */
void cellview_draw_2d(f32 x, f32 y);

/* What the last frame drew. */
const CellDrawStats *cellview_draw_stats(void);

/* Where the camera is, as "Exterior -25, 19 at x y z, facing d degrees". */
void cellview_where(char *out, size_t size);

/* The shown placed objects' triangles in the 3x3 outside (what makes a
 * heavy place: not those disabled), 0 inside. */
u32 cellview_3x3_triangles(void);

/* For scripted runs (scene/autotest.h): whether a cell is loading (or the
 * player waits to be placed); look along yaw (0 north, clockwise) and pitch,
 * in radians; the cell's name; the door faced, and where it leads, or who's
 * faced ("to" is empty then), if any; the message on screen ("" if none). */
bool cellview_busy(void);
void cellview_set_view(f32 yaw, f32 pitch);
const char *cellview_label(void);
bool cellview_facing(char *name, size_t name_size, char *to, size_t to_size);
const char *cellview_message(void); /* on the screen in the last frame, or "" */

/* Shows a message (a script's MessageBox) for so many seconds. */
void cellview_show_message(const char *text, float seconds);
/* The message shown by the last one, if it's still up: not any more, as the
 * caller shows it. NULL: none. */
const char *cellview_take_message(void);
/* Over a window that hides the page's own text, in a box; not over a talk,
 * which takes it. */
void cellview_draw_message(void);
/* For scripts (script/localscripts.h). The cells whose objects' scripts
 * run, as OpenMW's active cells: the interior, or the 3x3 around the
 * player, shown (a cell's scripts start when it's in); none while a place
 * is loading. At most max into out; returns how many. */
struct CellSlot;
bool cellview_in_world(void); /* a place is in, the player in it */
bool cellview_playing(void);  /* and walks it, rather than flying (tcl) */
bool cellview_in_interior(void);
bool cellview_outdoors(void); /* outside, or in an interior that behaves so (Mournhold's squares) */
/* The middle of the 3x3 of exterior cells round the player; false inside, or
 * before there is one. */
bool cellview_center(int *x, int *y);
/* The interior the player is in, once it's shown (NULL: outside, or not
 * yet), and whether an exterior cell is in the 3x3 and shown (or there's
 * nothing there to show). */
struct CellSlot *cellview_shown_interior(void);
bool cellview_shows_exterior(int x, int y);
/* The player walks (and is walked into), rather than flies. */
bool cellview_walking(void);
/* The player's cell's name as OpenMW's World::getCellName gives it, for
 * GetPCCell: an interior's or a named exterior's own name, else its
 * region's, else sDefaultCellname (the converter writes it into the
 * cell's file, or for an exterior with no file, into pack/extnames.txt).
 * NULL while loading. */
const char *cellview_cell_name(void);
/* The same for the exterior round a place, one of those loaded. */
const char *cellview_exterior_name(f32 east, f32 north);
int cellview_active_cells(struct CellSlot **out, int max);
/* Where the player stands (the feet, flying too), and how they're turned
 * as OpenMW keeps it: radians about x (positive looking down), y (0) and
 * z (the heading: 0 north, clockwise; -pi to pi). */
void cellview_player_position(guVector *feet);
void cellview_player_rotation(float rot[3]);
/* A script moving the player (SetPos, Move): the feet go there at once,
 * standing or falling from there; outside, somewhere not shown yet is a
 * teleport. Turning them (SetAngle, Rotate): pitch in radians, positive
 * looking up, and the heading. */
void cellview_move_player(const guVector *feet);
void cellview_turn_player(f32 pitch, f32 yaw);
/* A script sending the player somewhere (Position, PositionCell, COC,
 * COE), as a door does, done at the start of the next frame: into the
 * interior named exactly so (any case; feet NULL: where it starts, as coc
 * puts you), or outside (interior NULL) to the exterior the feet are in.
 * False (nothing done) if that isn't in the pack. */
bool cellview_teleport(const char *interior, const guVector *feet, f32 yaw);
bool cellview_has_interior(const char *name);
/* Collision off (flying) or on (walking), as tcl; true: on now. */
bool cellview_toggle_collision(void);
/* The land's height at x, y outside, where its cell is shown. */
bool cellview_land_height(f32 x, f32 y, f32 *height);
/* Whether the player changed cells since the scripts last ran (OpenMW's
 * CellChanged: another interior, an exterior, or the 3x3 moving); marked
 * unchanged once they have run. */
bool cellview_cell_changed(void);
void cellview_mark_cell_unchanged(void);

/* Where the view is (the eye, without head bobbing). */
void cellview_eye(guVector *eye);

/* The camera's position and the unit vector it looks along. */
void cellview_camera(guVector *eye, guVector *forward);

/* While held, the camera ignores the controls (cells still stream). */
void cellview_hold_camera(bool hold);

/* Checks that the loaded cell's data hasn't changed in memory since it
 * loaded, and says so in the console and the log (memcheck command). */
void cellview_memcheck(void);

/* Stops the cell loader. Call before closing the pack. */
void cellview_shutdown(void);

#endif
