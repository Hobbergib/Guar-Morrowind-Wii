#include <string.h>

#include "core/mem2.h"
#include "game/topiclinks.h"
#include "ui/talkrows.h"
#include "ui/uitext.h"

#define GAP 9.0f /* above an answer, a message and the choices: OpenMW's sectionBreak */

typedef struct Rows {
    TalkRow rows[TALKROWS_MAX];
    TalkRowLink links[TALKROWS_LINKS];
    f32 entry_y[TALKLOG_ENTRIES];
} Rows;

static Rows *s_rows;
static int s_count, s_link_count, s_entry_count;
static f32 s_height;

bool talkrows_init(void)
{
    s_rows = mem2_take(sizeof *s_rows, "a talk's rows");
    return s_rows != NULL;
}

int talkrows_count(void)
{
    return s_count;
}

const TalkRow *talkrows_at(int i)
{
    return &s_rows->rows[i];
}

const TalkRowLink *talkrows_link(int i)
{
    return &s_rows->links[i];
}

f32 talkrows_height(void)
{
    return s_height;
}

f32 talkrows_entry_y(int entry)
{
    return entry < s_entry_count ? s_rows->entry_y[entry > 0 ? entry : 0] : s_height;
}

/* A text's rows, with its links. */
static void add(const char *text, f32 width, TalkRowKind kind, int choice, const TopicLink *links,
                int link_count)
{
    const f32 line = uitext_line_height();
    int link = 0;
    size_t at = 0, next = 0;
    do {
        const size_t length = uitext_line(text + at, width, &next);
        if (s_count == TALKROWS_MAX)
            return;
        TalkRow *r = &s_rows->rows[s_count++];
        *r = (TalkRow){ .text = text + at,
                        .length = (u16)length,
                        .kind = (u8)kind,
                        .choice = (u8)choice,
                        .y = s_height,
                        .first_link = (u16)s_link_count };
        /* A name can go on in the next row. */
        for (; link < link_count && links[link].shown_start < at + length; link++) {
            if (links[link].shown_end > at && s_link_count < TALKROWS_LINKS) {
                const size_t start = links[link].shown_start, end = links[link].shown_end;
                s_rows->links[s_link_count++] =
                    (TalkRowLink){ (u16)(start > at ? start - at : 0),
                                   (u16)(end < at + length ? end - at : length),
                                   links[link].topic };
                r->links++;
            }
            if (links[link].shown_end > at + length)
                break;
        }
        s_height += line;
        at += next;
    } while (text[at]);
}

/* Entries from first on; false if the rows ran out. */
static bool lay_out_from(int first, const DialogueFile *file, const TalkLog *log, const Talk *talk,
                         const char *goodbye, const u8 *topics, f32 width)
{
    s_count = s_link_count = 0;
    s_height = 0.0f;
    s_entry_count = log->count;
    for (int i = 0; i < log->count; i++) {
        const TalkLogEntry *e = &log->entries[i];
        s_rows->entry_y[i] = s_height;
        if (i < first)
            continue;
        if (e->kind != TALKLOG_GREETING && i > first)
            s_height += GAP;
        if (e->title)
            add(log->text + e->title, width, ROW_TITLE, 0, NULL, 0);
        const char *text = log->text + e->text;
        TopicLink links[TALK_LINKS];
        const int n = e->kind != TALKLOG_MESSAGE && topics
                          ? topiclinks_find(file, topics, text, links, TALK_LINKS)
                          : 0;
        add(text, width, e->kind == TALKLOG_MESSAGE ? ROW_MESSAGE : ROW_TEXT, 0, links, n);
    }
    if (talk->choice_count || talk->goodbye)
        s_height += GAP;
    for (int i = 0; i < talk->choice_count; i++)
        add(talk->choices[i].text, width, ROW_CHOICE, i, NULL, 0);
    if (talk->goodbye)
        add(goodbye, width, ROW_GOODBYE, 0, NULL, 0);
    return s_count < TALKROWS_MAX;
}

void talkrows_lay_out(const DialogueFile *file, const TalkLog *log, const Talk *talk,
                      const char *goodbye, const u8 *topics, f32 width)
{
    if (!s_rows)
        return;
    int first = 0;
    while (!lay_out_from(first, file, log, talk, goodbye, topics, width) && first < log->count - 1)
        first += (log->count - first + 1) / 2; /* half of what was said first goes */
}
