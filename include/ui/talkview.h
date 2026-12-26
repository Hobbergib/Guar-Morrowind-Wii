/*
 * talkview.h - the window of a talk (game/talking.h), as OpenMW's
 * DialogueWindow in its controller mode: what's been said on the left; on
 * the right how much they like the player, the topics to ask about, and
 * Goodbye.
 *
 * Up and down pick a topic (the triggers go five at a time) and A asks about
 * it, or says goodbye; B always does. When they want an answer, up and down
 * pick one of the choices and A gives it (a single one needs no picking, and
 * with more none is picked at first, so that a press too many answers
 * nothing), and the text scrolls to show it; there's no leaving until then. A Wii Remote can point
 * at topics, at those named in what was said, and at the choices.
 *
 * What was said scrolls with left and right, a page at a time, or with the
 * second stick. An answer longer than the window starts at its beginning,
 * where OpenMW shows its end: fewer lines fit on a TV.
 *
 * Memory: .bss, some 4 KB, and the rows' (ui/talkrows.h).
 */
#ifndef GUAR_UI_TALKVIEW_H
#define GUAR_UI_TALKVIEW_H

/* During start-up: takes the memory. */
void talkview_init(void);

/* Once a frame while a talk is open: takes the controller. */
void talkview_update(void);

/* Between draw2d_begin() and video_end_frame(). */
void talkview_draw(void);

/* What's picked, for scripted runs: "Fargoth: latest rumors", "Fargoth
 * asks: Yes", or "Fargoth asks, out of sight: Yes" ("" when no talk is
 * open). */
const char *talkview_focus_text(void);

#endif
