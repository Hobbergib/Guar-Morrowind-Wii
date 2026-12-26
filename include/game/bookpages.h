/*
 * bookpages.h - text on the pages of an open book, as OpenMW's BookTypesetter
 * lays it out (apps/openmw/mwgui/bookpage.cpp): sections of wrapped lines,
 * one below the other, cut into pages. A section that fits on a page is
 * never split: with too little room left it begins the next one.
 *
 * Only where each page begins is kept; a page's lines are worked out again
 * when it's shown, so a long book costs little.
 *
 * Plain C, tested on a PC (tests/host/test_bookpages.c). Memory: the
 * caller's.
 */
#ifndef GUAR_GAME_BOOKPAGES_H
#define GUAR_GAME_BOOKPAGES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A section: a heading on lines of its own, then its text ("": none), and the
 * space below it. */
typedef struct BookSection {
    const char *heading, *text;
    float gap;
} BookSection;

/* What's in a book: its sections by number, valid until the next is asked
 * for. */
typedef struct BookContents {
    void (*section)(void *of, int number, BookSection *out);
    void *of;
    int sections;
} BookContents;

/* A page's size, and the font: a line's height, and how much of a text goes
 * on one (ui/uitext.h's uitext_line). */
typedef struct BookPaper {
    float width, height, line;
    size_t (*wrap)(const char *text, float width, size_t *next);
} BookPaper;

/* Where a page begins: a section's line. */
typedef struct BookPage {
    uint16_t section, line;
} BookPage;

/* The pages, at most most of them (then the last goes on past its end):
 * returns how many. */
int bookpages_lay_out(const BookPaper *paper, const BookContents *book, BookPage *pages, int most);

/* A line of a page. text isn't NUL-terminated; from is where it begins in
 * its section's heading or text. */
typedef struct BookLine {
    const BookSection *section;
    int number; /* the section's */
    const char *text;
    size_t from, length;
    bool heading;
    float y; /* its top, from the page's */
} BookLine;

/* Each line of a page in turn. */
void bookpages_show(const BookPaper *paper, const BookContents *book, const BookPage *pages,
                    int count, int page, void (*line)(void *to, const BookLine *line), void *to);

#endif
