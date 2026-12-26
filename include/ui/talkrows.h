/*
 * talkrows.h - what's been said in a talk as the rows its window shows: each
 * answer under its topic's name, wrapped to the window, with the topics it
 * names that can be asked about; the messages that came up; and at the end
 * the choices, or a goodbye (OpenMW's DialogueWindow::updateHistory).
 *
 * Memory: MEM2, once: TALKROWS_MAX rows and TALKROWS_LINKS links, 23 KB.
 */
#ifndef GUAR_UI_TALKROWS_H
#define GUAR_UI_TALKROWS_H

#include <stdbool.h>

#include <gccore.h>

#include "game/talk.h"
#include "game/talklog.h"

#define TALKROWS_MAX   1024 /* with more, what was said first isn't shown */
#define TALKROWS_LINKS 1024

typedef enum TalkRowKind { ROW_TITLE, ROW_TEXT, ROW_MESSAGE, ROW_CHOICE, ROW_GOODBYE } TalkRowKind;

typedef struct TalkRow {
    const char *text; /* not NUL-terminated */
    u16 length;
    u8 kind;
    u8 choice; /* a ROW_CHOICE's: more than one row can have the same */
    f32 y;     /* its top, from the first row's */
    u16 first_link, links;
} TalkRow;

typedef struct TalkRowLink {
    u16 start, end; /* in its row's text */
    s16 topic;
} TalkRowLink;

/* Takes the memory. False: none, and there are never any rows. */
bool talkrows_init(void);

/* Lays them out for a window width wide. topics: those that can be asked
 * about, a bit each (NULL: none can now). They point into the log's, the
 * talk's and goodbye's texts. */
void talkrows_lay_out(const DialogueFile *file, const TalkLog *log, const Talk *talk,
                      const char *goodbye, const u8 *topics, f32 width);

int talkrows_count(void);
const TalkRow *talkrows_at(int i);
const TalkRowLink *talkrows_link(int i);
f32 talkrows_height(void);

/* Where an entry of the log begins; its end for one after the last. */
f32 talkrows_entry_y(int entry);

#endif
