/* game/bookpages.c: where the pages of a book begin, beside OpenMW's own way
 * of finding them (BookTypesetter::complete, written out here), and what's on
 * them. */
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "game/bookpages.h"

#define SECTIONS 40
#define PAGES    10000

typedef struct Section {
    char heading[40], text[1200];
    int gap;
} Section;

static Section s_book[SECTIONS];

static void section(void *of, int number, BookSection *out)
{
    const Section *s = &((const Section *)of)[number];
    *out = (BookSection){ s->heading, s->text, (float)s->gap };
}

/* Every character is 10 wide; a line ends at a space or a newline. */
static size_t wrap(const char *text, float width, size_t *next)
{
    const size_t most = (size_t)(width / 10.0f);
    size_t end = 0, space = 0;
    while (text[end] && text[end] != '\n' && end < most) {
        if (text[end] == ' ')
            space = end;
        end++;
    }
    if (text[end] && text[end] != '\n' && text[end] != ' ' && space)
        end = space;
    *next = end + (text[end] == ' ' || text[end] == '\n');
    return end;
}

static int lines_of(const char *text, float width)
{
    int lines = 0;
    for (size_t next; *text; text += next, lines++)
        wrap(text, width, &next);
    return lines;
}

/* OpenMW's, with tops and bottoms in the whole book: the tops of its pages.
 * But for what bookpages.c says it leaves out. */
static int reference(int sections, float width, int height, int line, int *tops)
{
    int count = 0, start = 0, stop = 0, bottom = 0;
    for (int i = 0; i < sections; i++) {
        const int lines = lines_of(s_book[i].heading, width) + lines_of(s_book[i].text, width);
        if (!lines)
            continue;
        const int top = bottom, end = top + lines * line;
        if (stop == start)
            start = stop = top;
        const int left = height - (stop - start);
        const int needs = start == stop ? end - top : end - stop;
        if (needs <= height) {
            if (needs > left) {
                tops[count++] = start;
                start = top;
            }
            stop = end;
        } else {
            if (start != stop) /* no empty page */
                tops[count++] = start;
            start = top;
            stop = end;
            int rest = end - top;
            while (rest > height) { /* OpenMW: >=, which never ends if it's just that */
                int split = stop;
                for (int k = 0; k < lines; k++) {
                    if (top + (k + 1) * line > start + height) {
                        split = top + k * line;
                        break;
                    }
                }
                tops[count++] = start;
                start = stop = split;
                rest = end - split;
            }
            stop = end;
        }
        bottom = end + s_book[i].gap;
    }
    if (start != stop)
        tops[count++] = start;
    return count;
}

static int top_of(BookPage page, float width, int line)
{
    int bottom = 0;
    for (int i = 0; i < page.section; i++) {
        const int lines = lines_of(s_book[i].heading, width) + lines_of(s_book[i].text, width);
        bottom += lines ? lines * line + s_book[i].gap : 0;
    }
    return bottom + page.line * line;
}

static void words(char *out, int size, int most)
{
    int at = 0;
    for (int n = rand() % (most + 1); n > 0 && at < size - 12; n--) {
        for (int k = 1 + rand() % 9; k > 0; k--)
            out[at++] = (char)('a' + rand() % 26);
        out[at++] = rand() % 40 ? ' ' : '\n';
    }
    out[at ? at - 1 : 0] = '\0';
}

/* The pages' lines, one after the other, are the book's, and fit. */
typedef struct Reading {
    float height, line, last;
    int lines, section;
    size_t from;
    bool right, heading;
} Reading;

static void read_line(void *to, const BookLine *l)
{
    Reading *r = to;
    const Section *s = &s_book[l->number];
    const char *of = l->heading ? s->heading : s->text;
    r->right = r->right && strncmp(of + l->from, l->text, l->length) == 0 && l->y > r->last &&
               l->y + r->line <= r->height + 0.02f && l->number >= r->section &&
               (l->number > r->section || (r->heading && !l->heading) || l->from > r->from ||
                r->lines == 0);
    r->section = l->number;
    r->from = l->from;
    r->heading = l->heading;
    r->last = l->y;
    r->lines++;
}

static void test_random(void)
{
    static BookPage pages[PAGES];
    static int tops[PAGES];
    int split = 0, moved = 0, all = 0;
    for (int game = 0; game < 1500; game++) {
        const int sections = 1 + rand() % SECTIONS, line = 8 + rand() % 20;
        const int height = line + rand() % 300, width = 60 + rand() % 200;
        for (int i = 0; i < sections; i++) {
            words(s_book[i].heading, 40, rand() % 3 ? 3 : 0);
            words(s_book[i].text, 1200, rand() % 10 ? 40 : 160);
            s_book[i].gap = rand() % 3 ? 30 : rand() % 60;
        }
        const BookPaper paper = { (float)width, (float)height, (float)line, wrap };
        const BookContents book = { section, s_book, sections };
        const int count = bookpages_lay_out(&paper, &book, pages, PAGES);
        const int want = reference(sections, (float)width, height, line, tops);
        CHECK(count == want);
        bool same = count == want;
        for (int i = 0; i < count && same; i++)
            same = top_of(pages[i], (float)width, line) == tops[i];
        CHECK(same);
        Reading r = { .height = (float)height, .line = (float)line, .right = true };
        int lines = 0;
        for (int i = 0; i < count; i++) {
            r.last = -1.0f;
            const int before = r.lines;
            bookpages_show(&paper, &book, pages, count, i, read_line, &r);
            CHECK(r.lines > before);
            split += pages[i].line > 0;
            moved += i && !pages[i].line;
        }
        for (int i = 0; i < sections; i++)
            lines +=
                lines_of(s_book[i].heading, (float)width) + lines_of(s_book[i].text, (float)width);
        CHECK(r.right && r.lines == lines);
        all += count;
    }
    printf("bookpages: %d pages, %d of them amid a section, %d begun by one that didn't fit\n", all,
           split, moved);
}

static void test_edges(void)
{
    BookPage pages[4];
    const BookPaper paper = { 100.0f, 30.0f, 10.0f, wrap };
    memset(s_book, 0, sizeof s_book);
    BookContents book = { section, s_book, 2 };
    CHECK(bookpages_lay_out(&paper, &book, pages, 4) == 0); /* nothing in it */
    /* Five lines, on pages of three; no more pages than there's room for. */
    strcpy(s_book[0].text, "a\nb\nc\nd\ne");
    s_book[0].gap = 5;
    strcpy(s_book[1].heading, "f");
    CHECK(bookpages_lay_out(&paper, &book, pages, 4) == 3); /* two, a gap and one don't fit */
    CHECK(pages[1].section == 0 && pages[1].line == 3 && pages[2].section == 1);
    CHECK(bookpages_lay_out(&paper, &book, pages, 1) == 1);
    /* Just a page's worth: one page, and the next section on another. */
    strcpy(s_book[0].text, "a\nb\nc");
    CHECK(bookpages_lay_out(&paper, &book, pages, 4) == 2);
    CHECK(pages[1].section == 1 && pages[1].line == 0);
    Reading r = { .height = 30.0f, .line = 10.0f, .last = -1.0f, .right = true };
    bookpages_show(&paper, &book, pages, 2, 2, read_line, &r); /* no such page */
    bookpages_show(&paper, &book, pages, 2, -1, read_line, &r);
    CHECK(r.lines == 0);
}

int main(void)
{
    srand(7);
    test_random();
    test_edges();
    return check_done("bookpages");
}
