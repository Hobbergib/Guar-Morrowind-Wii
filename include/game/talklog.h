/*
 * talklog.h - what's been said in a talk so far, for its window: each thing
 * said, under its topic's title or none, and the messages that came up
 * (OpenMW's DialogueWindow::mHistoryContents).
 *
 * Plain C, tested on a PC (tests/host/test_talklog.c). Memory: the caller's
 * (game/talking.c: MEM2); when it's full, what was said first goes.
 */
#ifndef GUAR_GAME_TALKLOG_H
#define GUAR_GAME_TALKLOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TALKLOG_BYTES   (48 * 1024)
#define TALKLOG_ENTRIES 256

typedef enum TalkLogKind {
    TALKLOG_GREETING, /* an answer without a space above it: the talk's first */
    TALKLOG_ANSWER,
    TALKLOG_MESSAGE, /* "Your journal has been updated." */
} TalkLogKind;

typedef struct TalkLogEntry {
    uint16_t title, text; /* in the log's text; an empty title is none */
    uint8_t kind;         /* a TalkLogKind */
} TalkLogEntry;

typedef struct TalkLog {
    int count;
    uint32_t used, changes; /* bytes of text; a number that grows with each entry */
    TalkLogEntry entries[TALKLOG_ENTRIES];
    char text[TALKLOG_BYTES];
} TalkLog;

void talklog_clear(TalkLog *log);

/* Adds something said; title may be NULL. Too long a text is cut. */
void talklog_add(TalkLog *log, TalkLogKind kind, const char *title, const char *text);

#endif
