#include <string.h>

#include "game/talklog.h"

_Static_assert(TALKLOG_BYTES <= 0x10000, "an entry's texts are found with 16 bits");

void talklog_clear(TalkLog *log)
{
    log->count = 0;
    log->used = 1; /* the empty text, for no title */
    log->text[0] = '\0';
    log->changes++;
}

/* The first entry goes, and its texts: they're the first after the empty one. */
static void drop_first(TalkLog *log)
{
    const uint32_t next =
        log->count > 1 ? (log->entries[1].title ? log->entries[1].title : log->entries[1].text)
                       : log->used;
    const uint32_t gone = next - 1;
    memmove(log->text + 1, log->text + next, log->used - next);
    log->used -= gone;
    log->count--;
    for (int i = 0; i < log->count; i++) {
        TalkLogEntry *e = &log->entries[i];
        *e = log->entries[i + 1];
        e->text = (uint16_t)(e->text - gone);
        if (e->title)
            e->title = (uint16_t)(e->title - gone);
    }
}

static uint16_t keep(TalkLog *log, const char *text, size_t length)
{
    const uint32_t at = log->used;
    memcpy(log->text + at, text, length);
    log->text[at + length] = '\0';
    log->used += (uint32_t)length + 1;
    return (uint16_t)at;
}

void talklog_add(TalkLog *log, TalkLogKind kind, const char *title, const char *text)
{
    const size_t most = TALKLOG_BYTES / 4;
    size_t name = title ? strlen(title) : 0, length = strlen(text);
    name = name < most ? name : most;
    length = length < most ? length : most;
    while (log->count == TALKLOG_ENTRIES ||
           (log->count > 0 && log->used + name + length + 2 > TALKLOG_BYTES))
        drop_first(log);
    TalkLogEntry *e = &log->entries[log->count++];
    e->kind = (uint8_t)kind;
    e->title = name ? keep(log, title, name) : 0;
    e->text = keep(log, text, length);
    log->changes++;
}
