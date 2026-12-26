#include "game/bookpages.h"

/* Each line of a section in turn, till line says that's enough. Returns how
 * many there were. */
static int each_line(const BookPaper *paper, const BookSection *s,
                     bool (*line)(void *to, const BookLine *l, int i), void *to)
{
    int count = 0;
    for (int part = 0; part < 2; part++) {
        const char *text = part ? s->text : s->heading;
        size_t at = 0, next = 0;
        while (text && text[at]) {
            const size_t length = paper->wrap(text + at, paper->width, &next);
            const BookLine l = {
                .section = s, .text = text + at, .from = at, .length = length, .heading = !part
            };
            if (line && !line(to, &l, count))
                return count;
            count++;
            at += next ? next : 1; /* always on */
        }
    }
    return count;
}

typedef struct Pages {
    BookPage *at;
    int count, most;
} Pages;

static void begin_page(Pages *p, int section, int line)
{
    if (p->count < p->most)
        p->at[p->count++] = (BookPage){ (uint16_t)section, (uint16_t)line };
}

/* TypesetBookImpl::Typesetter::complete(), which puts a page down when it
 * ends; here it's when it begins. Two of its ways aren't kept: an empty page
 * before a first section that's longer than one, and no end to it when what's
 * left of a section fills a page exactly. */
int bookpages_lay_out(const BookPaper *paper, const BookContents *book, BookPage *pages, int most)
{
    Pages p = { pages, 0, most };
    const float full = paper->height + 0.01f; /* sums of line heights are rounded */
    float bottom = 0.0f;                      /* of what's on the page so far, and the gap below */
    float gap = 0.0f;
    for (int i = 0; i < book->sections && i <= UINT16_MAX; i++) {
        BookSection s = { "", "", 0.0f };
        book->section(book->of, i, &s);
        const int lines = each_line(paper, &s, NULL, NULL);
        if (!lines)
            continue;
        const float height = (float)lines * paper->line;
        const bool new_page = p.count == 0;
        const float needs = new_page ? height : gap + height;
        if (!new_page && bottom + needs <= full) {
            bottom += needs;
        } else {
            begin_page(&p, i, 0);
            bottom = height;
            /* Longer than a page: cut where a line doesn't fit any more. */
            const int fit = (int)(full / paper->line) > 0 ? (int)(full / paper->line) : 1;
            for (int first = 0; lines - first > fit;) {
                first += fit;
                begin_page(&p, i, first);
                bottom = (float)(lines - first) * paper->line;
            }
        }
        gap = s.gap;
    }
    return p.count;
}

typedef struct Showing {
    int number, first, end; /* lines of this section, from first to before end */
    float top;
    void (*line)(void *to, const BookLine *line);
    void *to;
    float height;
} Showing;

static bool show_line(void *of, const BookLine *l, int i)
{
    Showing *s = of;
    if (i >= s->end)
        return false;
    if (i < s->first)
        return true;
    BookLine shown = *l;
    shown.number = s->number;
    shown.y = s->top;
    s->top += s->height;
    s->line(s->to, &shown);
    return true;
}

void bookpages_show(const BookPaper *paper, const BookContents *book, const BookPage *pages,
                    int count, int page, void (*line)(void *to, const BookLine *line), void *to)
{
    if (page < 0 || page >= count)
        return;
    const BookPage from = pages[page];
    const BookPage end = page + 1 < count ? pages[page + 1] : (BookPage){ UINT16_MAX, UINT16_MAX };
    Showing s = { .line = line, .to = to, .height = paper->line };
    for (int i = from.section; i < book->sections && i <= end.section; i++) {
        BookSection section = { "", "", 0.0f };
        book->section(book->of, i, &section);
        s.number = i;
        s.first = i == from.section ? from.line : 0;
        s.end = i == end.section ? end.line : INT32_MAX;
        const float before = s.top;
        each_line(paper, &section, show_line, &s);
        if (s.top > before) /* one with nothing in it takes no room */
            s.top += section.gap;
    }
}
