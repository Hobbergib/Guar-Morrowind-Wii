/*
 * debugoverlay.h - the debug overlay in the bottom-left corner: build and
 * storage, memory arenas, draw calls, Wii Remote reports, frame times, and
 * the frame-time bar (gfx/perfbar.h).
 *
 * Shown or hidden with a button combo (ACTION_DEBUG_OVERLAY: Z + D-pad Down
 * on a GameCube controller, 1 + 2 on a Wii Remote, ZL + ZR on a Classic
 * Controller) or "set debug.overlay off" in the console. The choice is saved
 * in settings.cfg. Hidden, the cell page's text goes too (the cell's
 * details, the help lines, "Start or +"), leaving a clean view for
 * screenshots; what belongs to playing stays (a door's name, messages, the
 * dot mid-view).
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

/* Draws the overlay with its bottom-left corner at (x, bottom). Returns the
 * y of its top edge (bottom if hidden), so other text can sit above it. */
f32 debugoverlay_draw(f32 x, f32 bottom);

/* The see-through dark panel the overlay's text sits on: the text's area
 * (top-left x, y; w, h), with a margin round it. */
void debugoverlay_panel(f32 x, f32 y, f32 w, f32 h);

#endif
