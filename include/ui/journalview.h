/*
 * journalview.h - the journal's window (OpenMW's JournalWindowImpl, with its
 * controller mode): a book with everything written down, open at the end; and
 * over its right page a bookmark with the quests, or the topics people have
 * said something about, by their first letters. Picking one opens its own
 * pages.
 *
 * Left and right (or the triggers) turn the pages. One button brings up the
 * quests, another the topics; there up and down pick, A opens, and B goes
 * back. Finished quests are listed when asked for. A Wii Remote can also
 * point at the words written on the book, at the lists, and at the topics
 * named in the text.
 *
 * Memory: .bss, some 5 KB, and what ui/journalpages.h and ui/bookskin.h
 * take.
 */
#ifndef GUAR_UI_JOURNALVIEW_H
#define GUAR_UI_JOURNALVIEW_H

#include <stdbool.h>
#include <stddef.h>

/* During start-up: takes the memory. */
void journalview_init(void);

/* Opens it at its last pages; nothing without dialogue in the pack. */
void journalview_open(void);
void journalview_close(void);
bool journalview_is_open(void);

/* Once a frame while it's open: takes the controller. */
void journalview_update(void);

/* Between draw2d_begin() and video_end_frame(). */
void journalview_draw(void);

/* For scripted runs: "Journal: page 3 of 4", "Journal: ( F )", "Journal,
 * topics: Fargoth", "Journal, quests: ..., over" ("Journal, quests, out of
 * sight: ..." if it isn't drawn), "Journal, word: Next" and
 * "Journal, link: Fargoth" when pointed at ("" when closed); and all that's on
 * the two pages, its lines with a space between them. */
const char *journalview_focus_text(void);
void journalview_text(char *out, size_t size);

#endif
