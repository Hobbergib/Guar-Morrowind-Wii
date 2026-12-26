/*
 * journalpages.h - the journal open at two pages: the journal itself, and
 * over it a quest's or a topic's own (OpenMW's JournalWindowImpl, its stack of
 * books). game/journalbook.h says what's in them, game/bookpages.h where the
 * pages begin; here are the lines of the two that show, with the topics they
 * name.
 *
 * Opening one goes through all of its texts to find its pages: the entries'
 * are in memory; a topic's answers are each read from the pack, and so are
 * those on the pages turned to.
 *
 * Memory: MEM2, once: some 50 KB.
 */
#ifndef GUAR_UI_JOURNALPAGES_H
#define GUAR_UI_JOURNALPAGES_H

#include <stdbool.h>

#include <gccore.h>

#include "game/journalbook.h"

/* A page's size: the layout's. */
#define JOURNALPAGES_W 240.0f
#define JOURNALPAGES_H 320.0f

typedef struct PageLine {
    const char *text; /* not NUL-terminated */
    u16 length;
    u8 side; /* 0 the left page, 1 the right */
    bool heading;
    f32 y; /* its top, from the page's */
    u16 first_link, links;
} PageLine;

typedef struct PageLink {
    u16 start, end; /* in its line's text */
    s16 topic;
} PageLink;

/* Takes the memory. False: none, and there's no journal to show. */
bool journalpages_init(void);

/* The journal, at its last pages. False: the pack has no dialogue. */
bool journalpages_open(void);

/* A quest or a topic, from its first page, over the journal or in place of
 * the one that's there; and back to the journal, where it was. */
void journalpages_push(JournalBookKind kind, int about);
void journalpages_pop(void);
bool journalpages_over(void); /* there's one over the journal */

/* Two pages on or back. False: there are none. */
bool journalpages_turn(int by);
bool journalpages_can_turn(int by);
int journalpages_page(void); /* the left one, from 0 */
int journalpages_count(void);

/* Laid out again if the menus' font has changed. Once a frame. */
void journalpages_update(void);

int journalpages_lines(void);
const PageLine *journalpages_line(int i);
const PageLink *journalpages_link(int i);

/* The topics people have said something about, a bit each (journalbook.h). */
const u8 *journalpages_topics(void);

#endif
