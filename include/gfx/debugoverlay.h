/*
 * debugoverlay.h - the debug overlay in the screen's bottom corners: build
 * and storage, memory arenas, draw calls, Wii Remote reports, frame times,
 * and the frame-time bar (gfx/perfbar.h). Its text is drawn pixel for pixel
 * (debugtext_draw_crisp), with no panel behind it: the font's shadow keeps
 * it readable.
 *
 * Shown or hidden with a button combo (ACTION_DEBUG_OVERLAY: Z + D-pad Down
 * on a GameCube controller, 1 + 2 on a Wii Remote, ZL + ZR on a Classic
 * Controller; not in the menus, which hide it) or "set debug.overlay off" in
 * the console. The choice is saved in settings.cfg. Hidden, the cell page's text goes too (the
 * cell's details, the help lines, "Start or +"), leaving a clean view for screenshots; what belongs
 * to playing stays (a door's name, messages, the dot mid-view).
 */
#ifndef GUAR_GFX_DEBUGOVERLAY_H
#define GUAR_GFX_DEBUGOVERLAY_H

#include <stdbool.h>

#include <gccore.h>

#include "core/arena.h"

/* Registers the "debug.overlay" setting. */
void debugoverlay_init(void);

/* Arenas to show (usage and high-water mark). Up to 8. */
void debugoverlay_track_arena(const Arena *arena);

/* Logs every tracked arena's use and peak (at exit, so a log from the Wii
 * says whether memory stayed within budget). */
void debugoverlay_log_arenas(void);

bool debugoverlay_visible(void);

/* Model display lists the last frame drew (the overlay counts them). */
u32 debugoverlay_last_lists(void);

/* Call once per frame, after input_update(): handles the toggle combo. */
void debugoverlay_update(void);

/* How far the overlay's text keeps from the screen's edges, in canvas
 * units: near the edges (the maintainer debugs on a modern display, with no
 * overscan to hide them) but not on them. */
#define DEBUGOVERLAY_MARGIN_X 20.0f
#define DEBUGOVERLAY_MARGIN_Y 16.0f
f32 debugoverlay_left(void);  /* the left edge of the overlay's text */
f32 debugoverlay_right(void); /* ...and its right */

/* Draws the overlay's own corners: bottom left the build, storage and
 * memory; bottom right the draw calls, frame times and frame-time bar.
 * (The cell page draws its own in the top corners, with
 * debugoverlay_lines().) */
void debugoverlay_draw(void);

/* A line for the performance corner (bottom right, over the frame times),
 * from the page being drawn: printf-style, up to 8 a frame, shown at the
 * next debugoverlay_draw(). */
void debugoverlay_printf(GXColor color, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

/* Lines of overlay text (debugtext_draw_crisp), from y down, starting at x,
 * or ending at x if right; colors NULL for the overlay's own. Returns the y
 * under the last line. */
f32 debugoverlay_lines(f32 x, f32 y, bool right, int count, const char *const *lines,
                       const GXColor *colors);

#endif
