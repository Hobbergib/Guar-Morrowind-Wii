#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game/talking.h"
#include "gfx/draw2d.h"
#include "input/input.h"
#include "ui/bookskin.h"
#include "ui/journalpages.h"
#include "ui/journalview.h"
#include "ui/loadscreen.h"
#include "ui/menu.h"
#include "ui/uitext.h"

/* openmw_journal.layout, in the book. */
#define PAGE_Y      22.0f
#define NUMBER_Y    350.0f
#define WORDS_Y     350.0f
#define MARK_X      293.0f
#define LETTERS     26
#define LETTER_ROWS 13
#define LETTER_W    92.0f
#define LETTER_Y    10.0f
#define LETTER_H    19.0f /* at most: thirteen end above the words below them */
#define LIST_X      (MARK_X + 11.0f)
#define LIST_Y      43.0f
#define LIST_W      218.0f
#define LIST_H      206.0f
#define ITEM_GAP    2.0f
#define SHOULDER    5 /* how far the triggers go in a list */

static const f32 k_page_x[2] = { 30.0f, 295.0f };
static const f32 k_number_x[2] = { 150.0f, 410.0f };
static const f32 k_letter_x[2] = { MARK_X + 20.0f, MARK_X + 130.0f };

static const GXColor k_ink = { 0, 0, 0, 255 };
static const GXColor k_red = { 153, 0, 0, 255 };   /* journalHeaderColour */
static const GXColor k_over = { 51, 51, 51, 255 }; /* a finished quest: MW_QuestLink, checked */

/* What the pointer is on. */
typedef enum Spot { SPOT_NOTHING, SPOT_WORD, SPOT_LETTER, SPOT_ITEM, SPOT_LINK } Spot;

static bool s_ready, s_open;
/* OpenMW's own: the bookmark lies there; with the quests; with one letter's
 * topics (or else the letters); the quests that are over too. */
static bool s_options, s_quests, s_topics, s_all;
static int s_letter; /* picked */
static u16 s_items[2048];
static int s_item_count, s_item; /* the list's, and which is picked */
static Spot s_spot;
static int s_on; /* which word, letter, item or topic */
static char s_focus_text[160];

static f32 book_x(void)
{
    return floorf((UI_WIDTH - BOOKSKIN_W) * 0.5f);
}

static f32 book_y(void)
{
    const f32 room = menu_room_bottom() - UI_SAFE_Y;
    return UI_SAFE_Y + floorf(fmaxf(0.0f, room - BOOKSKIN_H) * 0.5f);
}

/* ---- the lists ----------------------------------------------------------- */

static const char *item_text(int i)
{
    return s_quests ? journal_name(s_items[i]) : dialoguefile_title(talking_file(), s_items[i]);
}

static f32 item_height(int i)
{
    f32 w, h;
    uitext_size(item_text(i), LIST_W, &w, &h);
    return h + ITEM_GAP;
}

static bool listing(void)
{
    return s_options && (s_quests || s_topics);
}

/* How far down the list is: OpenMW's keeps four above the one picked, once
 * there are that many; here only as many as leave room for all of it. */
static f32 list_top(void)
{
    f32 top = 0.0f, all = 0.0f, end = 0.0f;
    for (int i = 0; i < s_item_count; i++) {
        const f32 h = item_height(i);
        if (i >= 4 && i < s_item)
            top += h;
        all += h;
        if (i == s_item)
            end = all;
    }
    return fmaxf(0.0f, fminf(fmaxf(top, end - LIST_H), all - LIST_H));
}

/* Whether a row that begins y down the list's box is drawn: only whole ones. */
static bool row_drawn(f32 y, f32 height)
{
    return y >= -0.5f && y + height <= LIST_H + 0.5f;
}

/* For scripted runs. */
static bool picked_drawn(void)
{
    f32 y = -list_top();
    for (int i = 0; i < s_item; i++)
        y += item_height(i);
    return s_item >= s_item_count || row_drawn(y, item_height(s_item));
}

/* notifyQuests */
static void show_quests(void)
{
    s_quests = true;
    s_item_count = journalbook_quests(!s_all, s_items, (int)(sizeof s_items / sizeof s_items[0]));
    s_item = s_item < s_item_count ? s_item : s_item_count ? s_item_count - 1 : 0;
}

/* notifyTopics */
static void show_letters(void)
{
    s_quests = s_topics = false;
}

/* notifyIndexLinkClicked */
static void show_topics(int letter)
{
    s_topics = true;
    s_item_count =
        journalbook_topics_with(talking_file(), journalpages_topics(), (char)('A' + letter),
                                s_items, (int)(sizeof s_items / sizeof s_items[0]));
    s_item = 0;
}

/* notifyOptions: as it was left, the quests or the letters. */
static void show_options(void)
{
    s_options = true;
    s_topics = false;
    if (s_quests)
        show_quests();
    else
        show_letters();
}

/* notifyCancel */
static void cancel(void)
{
    if (s_topics)
        show_letters();
    else
        s_options = false;
}

static void toggle_all(void)
{
    s_all = !s_all;
    show_quests();
}

static void open_topic(int topic)
{
    journalpages_push(JOURNALBOOK_TOPIC, topic);
    s_options = s_topics = false;
}

static void open_item(int i)
{
    if (i < 0 || i >= s_item_count)
        return;
    if (!s_quests) {
        open_topic(s_items[i]);
        return;
    }
    journalpages_push(JOURNALBOOK_QUEST, s_items[i]);
    s_options = false;
}

/* ---- the words written on the book --------------------------------------- */

static bool word_there(BookWord w)
{
    switch (w) {
    case WORD_OPTIONS: return !s_options;
    case WORD_PREV: return !s_options && journalpages_can_turn(-1);
    case WORD_NEXT: return !s_options && journalpages_can_turn(1);
    case WORD_CLOSE: return !s_options && !journalpages_over();
    case WORD_JOURNAL: return !s_options && journalpages_over();
    case WORD_SHOW_ALL: return s_options && s_quests && !s_all;
    case WORD_SHOW_ACTIVE: return s_options && s_quests && s_all;
    default: return s_options;
    }
}

/* Where they are: the layout's, with Topics and Quests put beside Cancel. */
static UiRect word_rect(BookWord w)
{
    static const f32 k_at[WORD_COUNT][2] = {
        [WORD_OPTIONS] = { 40.0f, WORDS_Y },         [WORD_PREV] = { 205.0f, WORDS_Y },
        [WORD_NEXT] = { 300.0f, WORDS_Y },           [WORD_CLOSE] = { 460.0f, WORDS_Y },
        [WORD_JOURNAL] = { 460.0f, WORDS_Y },        [WORD_CANCEL] = { MARK_X + 92.0f, 290.0f },
        [WORD_SHOW_ALL] = { MARK_X + 83.0f, 15.0f }, [WORD_SHOW_ACTIVE] = { MARK_X + 76.0f, 15.0f },
        [WORD_TOPICS] = { MARK_X + 92.0f, 265.0f },  [WORD_QUESTS] = { MARK_X + 92.0f, 265.0f },
    };
    f32 x = book_x() + k_at[w][0];
    if (w == WORD_QUESTS)
        x += bookskin_word_rect(WORD_CANCEL, 0.0f, 0.0f).w;
    if (w == WORD_TOPICS)
        x -= bookskin_word_rect(WORD_TOPICS, 0.0f, 0.0f).w;
    return bookskin_word_rect(w, x, book_y() + k_at[w][1]);
}

/* B (JournalWindowImpl::onControllerButtonEvent). */
static void back(void)
{
    if (s_options) {
        cancel();
        s_quests = false;
    } else if (journalpages_over()) {
        journalpages_pop();
        if (s_quests) /* back to where it was picked */
            show_options();
    } else {
        journalview_close();
    }
}

static void press_word(BookWord w)
{
    switch (w) {
    case WORD_OPTIONS: show_options(); break;
    case WORD_PREV: journalpages_turn(-1); break;
    case WORD_NEXT: journalpages_turn(1); break;
    case WORD_CLOSE: journalview_close(); break;
    case WORD_JOURNAL: journalpages_pop(); break;
    case WORD_TOPICS: show_letters(); break;
    case WORD_QUESTS: show_quests(); break;
    case WORD_CANCEL: cancel(); break;
    default: toggle_all(); break;
    }
}

/* ---- the pointer --------------------------------------------------------- */

static UiRect letter_rect(int letter)
{
    const f32 line = fminf(uitext_line_height(), LETTER_H);
    return (UiRect){ book_x() + k_letter_x[letter / LETTER_ROWS],
                     book_y() + LETTER_Y + (f32)(letter % LETTER_ROWS) * line, LETTER_W, line };
}

/* The topic named at a point of the pages, or -1. */
static int link_at(f32 x, f32 y)
{
    for (int i = 0; i < journalpages_lines(); i++) {
        const PageLine *l = journalpages_line(i);
        const f32 top = book_y() + PAGE_Y + l->y, left = book_x() + k_page_x[l->side];
        if (y < top || y >= top + uitext_line_height() || (s_options && l->side))
            continue;
        for (int k = 0; k < l->links; k++) {
            const PageLink *link = journalpages_link(l->first_link + k);
            if (x >= left + uitext_part_width(l->text, link->start) &&
                x < left + uitext_part_width(l->text, link->end))
                return link->topic;
        }
    }
    return -1;
}

static void point(f32 x, f32 y)
{
    for (int w = 0; w < WORD_COUNT; w++) {
        const UiRect r = word_rect((BookWord)w);
        if (!word_there((BookWord)w) || !focus_at_rect(&r, x, y))
            continue;
        s_spot = SPOT_WORD;
        s_on = w;
        return;
    }
    if (listing()) {
        const UiRect list = { book_x() + LIST_X, book_y() + LIST_Y, LIST_W, LIST_H };
        f32 at = list.y - list_top();
        for (int i = 0; focus_at_rect(&list, x, y) && i < s_item_count; i++) {
            const f32 h = item_height(i);
            if (y >= at && y < at + h) {
                s_spot = SPOT_ITEM;
                s_on = i;
                return;
            }
            at += h;
        }
    }
    for (int i = 0; s_options && !listing() && i < LETTERS; i++) {
        const UiRect r = letter_rect(i);
        if (!focus_at_rect(&r, x, y))
            continue;
        s_spot = SPOT_LETTER;
        s_on = s_letter = i;
        return;
    }
    const int topic = link_at(x, y);
    if (topic >= 0) {
        s_spot = SPOT_LINK;
        s_on = topic;
    }
}

static void press_spot(void)
{
    switch (s_spot) {
    case SPOT_WORD: press_word((BookWord)s_on); break;
    case SPOT_LETTER: show_topics(s_on); break;
    case SPOT_ITEM: open_item(s_on); break;
    case SPOT_LINK: open_topic(s_on); break;
    default: break;
    }
}

/* ---- the controller ------------------------------------------------------ */

/* Up and down go round in their column, left and right between the two
 * (moveSelectedIndex). */
static void move_letter(int across, int down)
{
    if (down) {
        const int column = s_letter / LETTER_ROWS;
        s_letter =
            column * LETTER_ROWS + (s_letter % LETTER_ROWS + down + LETTER_ROWS) % LETTER_ROWS;
    }
    if (across)
        s_letter = (s_letter + LETTER_ROWS) % LETTERS;
}

static void jump(int by)
{
    s_item += by * SHOULDER;
    s_item = s_item >= s_item_count ? s_item_count - 1 : s_item;
    s_item = s_item < 0 ? 0 : s_item;
}

/* optionsModeButtonHandler */
static void update_options(void)
{
    const int down = menu_repeat(ACTION_UI_DOWN) - menu_repeat(ACTION_UI_UP);
    const int across = menu_repeat(ACTION_UI_RIGHT) - menu_repeat(ACTION_UI_LEFT);
    if (input_pressed(ACTION_ACTIVATE)) {
        if (s_spot != SPOT_NOTHING)
            press_spot();
        else if (listing())
            open_item(s_item);
        else
            show_topics(s_letter);
    } else if (input_pressed(ACTION_BACK)) {
        back();
    } else if (input_pressed(ACTION_QUESTS)) {
        if (s_quests)
            back();
        else
            show_quests();
    } else if (input_pressed(ACTION_TOPICS)) {
        if (s_quests)
            show_letters();
        else
            cancel();
    } else if (input_pressed(ACTION_SHOW_ALL) && s_quests) {
        toggle_all();
    } else if (listing() && s_item_count) {
        s_item = (s_item + down + s_item_count) % s_item_count;
        const int by = menu_repeat(ACTION_TAB_NEXT) - menu_repeat(ACTION_TAB_PREV) + across;
        if (by)
            jump(by);
    } else if (!listing()) {
        move_letter(across, down);
    }
}

static void update_pages(void)
{
    if (input_pressed(ACTION_ACTIVATE)) {
        press_spot();
    } else if (input_pressed(ACTION_BACK)) {
        back();
    } else if (input_pressed(ACTION_QUESTS)) {
        show_options();
        show_quests();
    } else if (input_pressed(ACTION_TOPICS)) {
        show_options();
        show_letters();
    } else if (input_pressed(ACTION_UI_LEFT) || input_pressed(ACTION_TAB_PREV)) {
        journalpages_turn(-1);
    } else if (input_pressed(ACTION_UI_RIGHT) || input_pressed(ACTION_TAB_NEXT)) {
        journalpages_turn(1);
    } else if (input_pressed(ACTION_JOURNAL)) { /* on a button of its own */
        journalview_close();
    }
}

void journalview_init(void)
{
    bookskin_init();
    s_ready = journalpages_init();
}

void journalview_open(void)
{
    if (!s_ready || s_open || !journalpages_open())
        return;
    s_open = true;
    s_options = s_topics = false;
    s_item = 0;
    s_spot = SPOT_NOTHING;
}

void journalview_close(void)
{
    s_open = false;
}

bool journalview_is_open(void)
{
    return s_open;
}

void journalview_update(void)
{
    if (loadscreen_active()) { /* a script sent the player elsewhere */
        input_consume();
        return;
    }
    journalpages_update();
    f32 x, y;
    s_spot = SPOT_NOTHING;
    if (menu_pointer(&x, &y))
        point(x, y);
    if (input_pressed(ACTION_MENU))
        journalview_close(); /* as Esc leaves any window of OpenMW's */
    else if (s_options)
        update_options();
    else
        update_pages();
    s_spot = SPOT_NOTHING; /* what's under it now may be something else */
    if (s_open && menu_pointer(&x, &y))
        point(x, y);
    input_consume(); /* the game doesn't see it */
}

/* ---- drawing ------------------------------------------------------------- */

static void draw_line(const PageLine *l)
{
    const f32 y = book_y() + PAGE_Y + l->y;
    f32 x = book_x() + k_page_x[l->side];
    size_t at = 0;
    for (int k = 0; k < l->links; k++) {
        const PageLink *link = journalpages_link(l->first_link + k);
        const bool on = s_spot == SPOT_LINK && s_on == link->topic;
        x += uitext_draw_part(x, y, k_ink, l->text + at, link->start - at);
        x += uitext_draw_part(x, y, uitext_color(on ? UI_JOURNAL_LINK_OVER : UI_JOURNAL_LINK),
                              l->text + link->start, (size_t)(link->end - link->start));
        at = link->end;
    }
    uitext_draw_part(x, y, l->heading ? k_red : k_ink, l->text + at, l->length - at);
}

static void draw_letters(void)
{
    for (int i = 0; i < LETTERS; i++) {
        const UiRect r = letter_rect(i);
        const char text[] = { '(', ' ', (char)('A' + i), ' ', ')', '\0' };
        uitext_draw_centered(r.x + r.w * 0.5f, r.y,
                             i == s_letter ? k_red : uitext_color(UI_JOURNAL_TOPIC), text);
    }
}

static void draw_list(void)
{
    f32 y = -list_top();
    for (int i = 0; i < s_item_count; i++) {
        const f32 h = item_height(i);
        if (row_drawn(y, h)) {
            const bool on = s_spot == SPOT_ITEM && s_on == i;
            const bool done = s_quests && s_all && journalbook_quest_over(s_items[i]);
            uitext_draw(book_x() + LIST_X, book_y() + LIST_Y + y, LIST_W,
                        on            ? uitext_color(UI_JOURNAL_TOPIC_OVER)
                        : i == s_item ? k_red
                        : done        ? k_over
                                      : uitext_color(UI_JOURNAL_TOPIC),
                        item_text(i));
        }
        y += h;
    }
}

static void draw_hints(void)
{
    MenuHint hints[9];
    int n = 0;
    if (s_options || s_spot != SPOT_NOTHING)
        hints[n++] = (MenuHint){ ACTION_ACTIVATE, "Select" };
    hints[n++] = (MenuHint){ ACTION_BACK, s_options || journalpages_over() ? "Back" : "Close" };
    hints[n++] = (MenuHint){ ACTION_QUESTS, "Quests" };
    hints[n++] = (MenuHint){ ACTION_TOPICS, "Topics" };
    if (s_options && s_quests) {
        hints[n++] = (MenuHint){ ACTION_SHOW_ALL, s_all ? "Show active" : "Show all" };
    } else if (!s_options && journalpages_count() > 2) {
        hints[n++] = (MenuHint){ ACTION_UI_LEFT, "" };
        hints[n++] = (MenuHint){ ACTION_UI_RIGHT, "Page" };
    }
    hints[n] = (MenuHint){ ACTION_COUNT, NULL };
    menu_draw_hints(hints);
}

void journalview_draw(void)
{
    if (!s_open || talking_is_open() || menu_is_open() || loadscreen_active())
        return;
    const f32 x = book_x(), y = book_y();
    bookskin_book(x, y);
    for (int i = 0; i < journalpages_lines(); i++)
        if (!s_options || !journalpages_line(i)->side) /* the bookmark lies on the right one */
            draw_line(journalpages_line(i));
    for (int side = 0; side < 2 && journalpages_page() + side < journalpages_count(); side++)
        uitext_printf(x + k_number_x[side], y + NUMBER_Y, -1.0f, k_ink, "%d",
                      journalpages_page() + side + 1);
    if (s_options) {
        bookskin_bookmark(x + MARK_X, y);
        if (listing())
            draw_list();
        else
            draw_letters();
    }
    for (int w = 0; w < WORD_COUNT; w++) {
        if (!word_there((BookWord)w))
            continue;
        const UiRect r = word_rect((BookWord)w);
        bookskin_word((BookWord)w, r.x, r.y, s_spot == SPOT_WORD && s_on == w);
    }
    draw_hints();
}

/* ---- for scripted runs --------------------------------------------------- */

const char *journalview_focus_text(void)
{
    s_focus_text[0] = '\0';
    if (!s_open)
        return s_focus_text;
    if (s_spot == SPOT_LINK)
        snprintf(s_focus_text, sizeof s_focus_text, "Journal, link: %.90s",
                 dialoguefile_title(talking_file(), s_on));
    else if (s_spot == SPOT_WORD)
        snprintf(s_focus_text, sizeof s_focus_text, "Journal, word: %s",
                 bookskin_word_text((BookWord)s_on));
    else if (listing())
        snprintf(s_focus_text, sizeof s_focus_text, "Journal, %s%s: %.90s%s",
                 s_quests ? "quests" : "topics", picked_drawn() ? "" : ", out of sight",
                 s_item < s_item_count ? item_text(s_item) : "none",
                 s_quests && s_item < s_item_count && journalbook_quest_over(s_items[s_item])
                     ? ", over"
                     : "");
    else if (s_options)
        snprintf(s_focus_text, sizeof s_focus_text, "Journal: ( %c )", 'A' + s_letter);
    else
        snprintf(s_focus_text, sizeof s_focus_text, "Journal%s: page %d of %d",
                 journalpages_over() ? ", over it" : "", journalpages_page() + 1,
                 journalpages_count());
    return s_focus_text;
}

void journalview_text(char *out, size_t size)
{
    size_t at = 0;
    out[0] = '\0';
    for (int i = 0; s_open && i < journalpages_lines(); i++) {
        const PageLine *l = journalpages_line(i);
        if (at + l->length + 2 > size)
            return;
        memcpy(out + at, l->text, l->length);
        at += l->length;
        out[at++] = ' ';
        out[at] = '\0';
    }
}
