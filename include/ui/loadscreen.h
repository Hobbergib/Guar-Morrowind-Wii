/*
 * loadscreen.h - the loading screen, as OpenMW's (apps/openmw/mwgui/
 * loadingscreen.cpp, LoadingScreen).
 *
 * While a place loads, OpenMW shows one of two backgrounds:
 *
 * - with no game going yet (StateManager's State_NoGame: starting a new
 *   game, or loading a save), a "wallpaper": a random picture from the
 *   splash/ folder (the converter's splash/NAME.gtx and pack/splash.txt), at
 *   4:3 with black either side on a wider screen, changed for another random
 *   one every 5 seconds. Guar has no saves yet, so this is the load at
 *   start-up: the start cell (a new game);
 * - in a game (doors, coc, coe, scripts' teleports), the frame drawn just
 *   before the load, without the interface (a copy taken before the GUI is
 *   drawn): the world stands still behind the loading box. cellview draws
 *   that frame once more as the load starts and loadscreen_capture() copies
 *   it from the EFB (GX_CopyTex).
 *
 * In front, at the bottom, the loading box (openmw_loading_screen.layout):
 * "Loading Area" and a progress bar. In a game it shows only once the load
 * has taken 50 ms (less the share already done times 100 ms), so quick
 * loads don't flash it (needToDrawLoadingScreen).
 *
 * Memory: one buffer of MEM2 for the background, taken once at start-up
 * (mem2_take): a splash (640 x 480 RGB565, 600 KB) or a copy of the EFB
 * (its width x height in RGB565: 600 KB at 480 lines, 660 KB at 528), never
 * both, as OpenMW shows one or the other. A splash is read into it from the
 * pack when shown (gamedata_load, on the main thread: the game is loading
 * anyway). The list of splash names comes from the heap once at start-up.
 */
#ifndef GUAR_UI_LOADSCREEN_H
#define GUAR_UI_LOADSCREEN_H

#include <stdbool.h>

#include <gccore.h>

/* After video_init(), gamedata_init() and font_init(). */
void loadscreen_init(void);

/* LoadingScreen::loadingOn: a load starts. wallpaper: no game yet (show a
 * splash); otherwise the frame copied by loadscreen_capture() just before
 * is shown, if there is one. A load that starts while one is showing
 * carries on with it (OpenMW's nested loads). */
void loadscreen_begin(bool wallpaper);

/* Copies the EFB as it is (the 3D world just drawn, nothing over it) into
 * the buffer, for the next loadscreen_begin(false); clears the EFB to the
 * clear colour. GX only: it doesn't wait for the GPU. */
void loadscreen_capture(void);

/* How far along the load is, 0 to 1 (Listener::setProgress): the bar only
 * grows within a load. */
void loadscreen_progress(f32 fill);

/* LoadingScreen::loadingOff. */
void loadscreen_end(void);

bool loadscreen_active(void);

/* Main loop, after the page's own 2D: the background and the box, while a
 * load (or a preview: the splash command) is on; changes the wallpaper
 * every 5 seconds. */
void loadscreen_draw(void);

/* What the last loading screen showed, for scripted tests: "splash <pack
 * name>", "frame" (a copy of the world), "black" (no splash or copy to show)
 * or "none" (nothing has loaded yet). */
const char *loadscreen_last(void);

#endif
