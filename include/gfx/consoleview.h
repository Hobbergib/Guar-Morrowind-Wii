/*
 * consoleview.h - draws the debug console (core/console.h) over the screen.
 */
#ifndef GUAR_GFX_CONSOLEVIEW_H
#define GUAR_GFX_CONSOLEVIEW_H

/* Draws the console if it's open. Call inside draw2d_begin(), last, so it
 * sits on top of everything. */
void consoleview_draw(void);

#endif
