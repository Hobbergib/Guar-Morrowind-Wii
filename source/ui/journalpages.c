#include <string.h>

#include <ogc/lwp_watchdog.h>

#include "core/log.h"
#include "core/mem2.h"
#include "game/journaltext.h"
#include "game/talk.h"
#include "game/topiclinks.h"
#include "ui/journalpages.h"
#include "ui/uitext.h"

#define PAGES       4096 /* the journal's: with all of the game's entries it has some 2,000 */
#define TOPIC_PAGES 512
#define LINES       96 /* on two pages */
#define LINKS       128
#define WORDS       8192 /* bytes on them */
#define ROOM        8192 /* for putting a section together */

typedef struct Book {
    JournalBook what;
    BookPage *pages;
    int most, count, page;
} Book;

typedef struct Memory {
    BookPage pages[PAGES], topic_pages[TOPIC_PAGES];
    Book books[2]; /* the journal, and what's over it */
    PageLine lines[LINES];
    PageLink links[LINKS];
    TopicLink found[TALK_LINKS]; /* the section's that's being shown */
    u8 topics[TALK_TOPICS / 8];
    char words[WORDS], room[ROOM];
} Memory;

static Memory *s_m;
static const JournalBookHost *s_host;
static bool s_over;
static int s_line_count, s_link_count, s_found;
static size_t s_words_used;
static size_t s_own;  /* where the section's own words begin */
static int s_section; /* whose links are found, or -1 */
static int s_side;
static f32 s_line_height; /* laid out with */

bool journalpages_init(void)
{
    s_m = mem2_take(sizeof *s_m, "the journal's pages");
    if (!s_m)
        return false;
    memset(s_m, 0, sizeof *s_m);
    s_m->books[0].pages = s_m->pages;
    s_m->books[0].most = PAGES;
    s_m->books[1].pages = s_m->topic_pages;
    s_m->books[1].most = TOPIC_PAGES;
    journaltext_init();
    return true;
}

static Book *top(void)
{
    return &s_m->books[s_over];
}

static void section(void *of, int number, BookSection *out)
{
    const Book *b = of;
    journalbook_section(&b->what, s_host, number, s_m->room, sizeof s_m->room, out, &s_own);
}

static BookContents contents(Book *b)
{
    return (BookContents){ section, b, journalbook_sections(&b->what) };
}

static BookPaper paper(void)
{
    return (BookPaper){ JOURNALPAGES_W, JOURNALPAGES_H, uitext_line_height(), uitext_line };
}

/* The topics a line names: its part of the section's, each on every line it
 * goes on over. */
static void add_links(PageLine *to, const BookLine *l)
{
    if (s_section != l->number) {
        s_section = l->number;
        s_found = topiclinks_find(s_host->file, s_m->topics, l->section->text + s_own, s_m->found,
                                  TALK_LINKS);
    }
    for (int i = 0; i < s_found && s_link_count < LINKS; i++) {
        const size_t start = s_own + s_m->found[i].shown_start,
                     end = s_own + s_m->found[i].shown_end, line_end = l->from + l->length;
        if (end <= l->from || start >= line_end)
            continue;
        s_m->links[s_link_count++] =
            (PageLink){ .start = (u16)(start > l->from ? start - l->from : 0),
                        .end = (u16)((end < line_end ? end : line_end) - l->from),
                        .topic = s_m->found[i].topic };
        to->links++;
    }
}

static void add_line(void *to, const BookLine *l)
{
    (void)to;
    if (s_line_count == LINES || s_words_used + l->length > WORDS)
        return;
    PageLine *line = &s_m->lines[s_line_count++];
    char *words = s_m->words + s_words_used;
    memcpy(words, l->text, l->length);
    s_words_used += l->length;
    *line = (PageLine){ .text = words,
                        .length = (u16)l->length,
                        .side = (u8)s_side,
                        .heading = l->heading,
                        .y = l->y,
                        .first_link = (u16)s_link_count };
    if (!l->heading)
        add_links(line, l);
}

/* The lines of the two pages the book's open at. */
static void show(void)
{
    Book *b = top();
    const BookPaper p = paper();
    const BookContents c = contents(b);
    s_line_count = s_link_count = 0;
    s_words_used = 0;
    for (s_side = 0; s_side < 2; s_side++) {
        s_section = -1;
        bookpages_show(&p, &c, b->pages, b->count, b->page + s_side, add_line, NULL);
    }
}

static void lay_out(Book *b)
{
    const u64 start = gettime();
    const BookPaper p = paper();
    const BookContents c = contents(b);
    b->count = bookpages_lay_out(&p, &c, b->pages, b->most);
    s_line_height = p.line;
    log_info("journal", "%d pages of %d in %u ms", b->count, c.sections,
             (unsigned)ticks_to_millisecs(gettime() - start));
}

bool journalpages_open(void)
{
    s_host = s_m ? journaltext_host() : NULL;
    if (!s_host || s_host->file->topic_count > TALK_TOPICS)
        return false;
    journalbook_topics(s_host->file, s_m->topics);
    s_over = false;
    Book *b = top();
    journalbook_open(&b->what, JOURNALBOOK_ALL, 0, s_host->file);
    lay_out(b);
    b->page = (b->count - 1) & ~1;
    show();
    return true;
}

void journalpages_push(JournalBookKind kind, int about)
{
    s_over = true;
    Book *b = top();
    journalbook_open(&b->what, kind, about, s_host->file);
    if (kind == JOURNALBOOK_TOPIC)
        journaltext_read_ahead(&b->what);
    lay_out(b);
    b->page = 0;
    show();
}

void journalpages_pop(void)
{
    s_over = false;
    show();
}

bool journalpages_over(void)
{
    return s_over;
}

bool journalpages_can_turn(int by)
{
    const Book *b = top();
    return by > 0 ? b->page + 2 < b->count : b->page >= 2;
}

bool journalpages_turn(int by)
{
    if (!journalpages_can_turn(by))
        return false;
    top()->page += by > 0 ? 2 : -2;
    show();
    return true;
}

int journalpages_page(void)
{
    return top()->page;
}

int journalpages_count(void)
{
    return top()->count;
}

void journalpages_update(void)
{
    if (s_line_height == uitext_line_height())
        return;
    for (int i = 0; i <= s_over; i++) { /* as far through each as it was */
        Book *b = &s_m->books[i];
        const BookPage at = b->count ? b->pages[b->page] : (BookPage){ 0, 0 };
        lay_out(b);
        b->page = 0;
        while (b->page + 2 < b->count && b->pages[b->page + 2].section <= at.section)
            b->page += 2;
    }
    show();
}

int journalpages_lines(void)
{
    return s_line_count;
}

const PageLine *journalpages_line(int i)
{
    return &s_m->lines[i];
}

const PageLink *journalpages_link(int i)
{
    return &s_m->links[i];
}

const u8 *journalpages_topics(void)
{
    return s_m->topics;
}
