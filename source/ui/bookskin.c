#include <stdio.h>

#include "core/arena.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "gfx/draw2d.h"
#include "gfx/texture.h"
#include "ui/bookskin.h"
#include "ui/uitext.h"

#define MEMORY     (208 * 1024)
#define WORD_W     64.0f
#define WORD_H     32.0f
#define NEXT_CROP  7.0f   /* the English word's picture has a strip of garbage at its right end */
#define BOOK_LEFT  70.0f  /* the picture has as much room beside the book */
#define BOOK_W     705.0f /* and is drawn this wide */
#define BOOKMARK_W 386.0f
#define BOOKMARK_H 350.0f
#define MARK_SHOWN                                                                 \
    246.0f /* of that, what the bookmark covers: its picture is clear to the right \
            */

typedef struct Picture {
    GXTexObj texture;
    f32 w, h; /* 0: the pack hasn't it */
} Picture;

static Picture s_book, s_bookmark, s_words[WORD_COUNT][2]; /* idle, over */

/* tools/converter/uiskin.py's names, and the words. */
static const char *const k_words[WORD_COUNT][2] = {
    [WORD_OPTIONS] = { "options", "Options" },
    [WORD_PREV] = { "prev", "Prev" },
    [WORD_NEXT] = { "next", "Next" },
    [WORD_CLOSE] = { "close", "Close" },
    [WORD_JOURNAL] = { "journal", "Journal" },
    [WORD_TOPICS] = { "topics", "Topics" },
    [WORD_QUESTS] = { "quests", "Quests" },
    [WORD_CANCEL] = { "cancel", "Cancel" },
    [WORD_SHOW_ALL] = { "quests_all", "Show All" },
    [WORD_SHOW_ACTIVE] = { "quests_active", "Show Active" },
};

static const GXColor k_white = { 255, 255, 255, 255 };
static const GXColor k_parchment = { 196, 180, 134, 255 }, k_mark = { 176, 156, 100, 255 };
static const GXColor k_ink = { 0, 0, 0, 255 }, k_ink_over = { 130, 60, 0, 255 };

static bool load(Picture *p, const char *name, Arena *arena)
{
    size_t size = 0;
    void *file = gamedata_size(name) ? gamedata_load(name, arena, &size) : NULL;
    if (!file || !texture_init_gtx(&p->texture, file, size, NULL))
        return false;
    p->w = (f32)GX_GetTexObjWidth(&p->texture);
    p->h = (f32)GX_GetTexObjHeight(&p->texture);
    return true;
}

void bookskin_init(void)
{
    void *memory = mem2_take(MEMORY, "the journal's pictures");
    if (!memory)
        return;
    Arena arena;
    arena_init(&arena, "bookskin", memory, MEMORY);
    int missing = !load(&s_book, "ui/book.gtx", &arena);
    missing += !load(&s_bookmark, "ui/bookmark.gtx", &arena);
    for (int w = 0; w < WORD_COUNT; w++) {
        for (int over = 0; over < 2; over++) {
            char name[48];
            snprintf(name, sizeof name, "ui/book_%s_%s.gtx", k_words[w][0], over ? "over" : "idle");
            missing += !load(&s_words[w][over], name, &arena);
        }
    }
    GX_InvalidateTexAll();
    log_info("bookskin", "the journal's pictures: %u KB%s", (unsigned)(arena.used / 1024),
             missing ? "; what the pack hasn't is drawn plain" : "");
}

void bookskin_book(float x, float y)
{
    if (!s_book.w) {
        draw2d_rect(x, y, BOOKSKIN_W, BOOKSKIN_H, k_parchment);
        return;
    }
    draw2d_bind_texture(&s_book.texture);
    draw2d_textured_rect(x - BOOK_LEFT, y, BOOK_W, BOOKSKIN_H, 0.0f, 0.0f, 1.0f, 1.0f, k_white);
}

void bookskin_bookmark(float x, float y)
{
    if (!s_bookmark.w) {
        draw2d_rect(x, y, MARK_SHOWN, BOOKMARK_H, k_mark);
        return;
    }
    draw2d_bind_texture(&s_bookmark.texture);
    draw2d_textured_rect(x, y, BOOKMARK_W, BOOKMARK_H, 0.0f, 0.0f, 1.0f, 1.0f, k_white);
}

const char *bookskin_word_text(BookWord word)
{
    return k_words[word][1];
}

/* What of a word's picture is drawn (BookWindowBase::adjustButton, and
 * JournalWindowImpl's care of "Next"): its own size. */
static f32 shown_width(BookWord word, const Picture *p)
{
    return word == WORD_NEXT && p->w == WORD_W ? p->w - NEXT_CROP : p->w;
}

UiRect bookskin_word_rect(BookWord word, float x, float y)
{
    const Picture *p = &s_words[word][0];
    return (UiRect){ x, y, p->w ? shown_width(word, p) : WORD_W, p->w ? p->h : WORD_H };
}

void bookskin_word(BookWord word, float x, float y, bool over)
{
    const Picture *p = &s_words[word][over];
    if (!p->w) {
        uitext_draw(x, y, -1.0f, over ? k_ink_over : k_ink, k_words[word][1]);
        return;
    }
    const f32 w = shown_width(word, p);
    draw2d_bind_texture((GXTexObj *)&p->texture);
    draw2d_textured_rect(x, y, w, p->h, 0.0f, 0.0f, w / p->w, 1.0f, k_white);
}
