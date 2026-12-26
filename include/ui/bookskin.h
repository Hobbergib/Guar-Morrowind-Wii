/*
 * bookskin.h - the game's open book, which the journal is drawn on
 * (openmw_journal.layout): its picture, the bookmark that lies over the right
 * page with lists on it, and the handwritten words that are its buttons.
 *
 * They come from the pack (tools/converter/uiskin.py: ui/book*.gtx). What it
 * hasn't is drawn plain: parchment, and the words in the menus' font.
 *
 * Memory: one block of MEM2, taken once at start-up, as large as they are in
 * the pack: 193 KB for the game's, at most 1.7 MB for a mod's.
 */
#ifndef GUAR_UI_BOOKSKIN_H
#define GUAR_UI_BOOKSKIN_H

#include <stdbool.h>

#include "ui/focus.h"

/* The size OpenMW's layout has the book in. */
#define BOOKSKIN_W 565.0f
#define BOOKSKIN_H 390.0f

typedef enum BookWord {
    WORD_OPTIONS,
    WORD_PREV,
    WORD_NEXT,
    WORD_CLOSE,
    WORD_JOURNAL,
    WORD_TOPICS,
    WORD_QUESTS,
    WORD_CANCEL,
    WORD_SHOW_ALL,
    WORD_SHOW_ACTIVE,
    WORD_COUNT
} BookWord;

/* After gamedata_init(). */
void bookskin_init(void);
int bookskin_missing(void); /* how many pictures aren't there */

void bookskin_book(float x, float y);
void bookskin_bookmark(float x, float y);

const char *bookskin_word_text(BookWord word);

/* A word's place with its top left corner at x, y; drawn, over: pointed at. */
UiRect bookskin_word_rect(BookWord word, float x, float y);
void bookskin_word(BookWord word, float x, float y, bool over);

#endif
