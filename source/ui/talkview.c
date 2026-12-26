#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game/talking.h"
#include "gfx/draw2d.h"
#include "gfx/video.h"
#include "input/input.h"
#include "ui/focus.h"
#include "ui/loadscreen.h"
#include "ui/menu.h"
#include "ui/talkrows.h"
#include "ui/talkview.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"
#include "world/gmst.h"

/* OpenMW's layout (files/data/mygui/openmw_dialogue_window.layout), as wide
 * as a TV surely shows. */
#define WINDOW_X     UI_SAFE_X
#define WINDOW_W     (UI_WIDTH - 2.0f * WINDOW_X)
#define WINDOW_TOP   MENU_WINDOW_TOP
#define MARGIN       8.0f
#define LIST_W       166.0f
#define BAR_H        18.0f /* how much they like the player */
#define TEXT_PAD     8.0f
#define SCROLL_W     8.0f
#define ROW_PAD      3.0f   /* above and below a topic: OpenMW's sVerticalPadding */
#define SCROLL_SPEED 480.0f /* a second, with the stick all the way */
#define SHOULDER     5

typedef struct Panes {
    UiRect window, said, text, bar, list, goodbye;
    bool likes; /* there's a bar */
} Panes;

static uint32_t s_talk; /* talking_number() */
static uint32_t s_seen; /* talking_changes() the rows are of */
static uint32_t s_log_seen;
static f32 s_line; /* the menus' line height they were laid out with: ui.font can change */
static bool s_ready;
static int s_topics[1024], s_topic_count; /* in the list's order */
static int s_focus;                       /* a topic's place; s_topic_count: Goodbye */
static int s_choice;                      /* the choice picked, or -1 */
static f32 s_scroll;                      /* how far down what was said is */
static f32 s_list_top;                    /* and the list */
static int s_link = -1;                   /* a topic pointed at in what was said */
static char s_focus_text[160];

static const char *goodbye_text(void)
{
    return gmst_string("sGoodbye", "Goodbye");
}

static Panes panes(void)
{
    Panes p;
    const f32 bottom = menu_room_bottom(), inner = UISKIN_BORDER + MARGIN;
    p.window = (UiRect){ WINDOW_X, WINDOW_TOP, WINDOW_W, bottom - WINDOW_TOP };
    const f32 top = WINDOW_TOP + UISKIN_BORDER + UISKIN_CAPTION_H + MARGIN;
    const f32 low = bottom - inner, right = WINDOW_X + WINDOW_W - inner;
    const f32 left = WINDOW_X + inner, split = right - LIST_W;
    p.said = (UiRect){ left, top, split - MARGIN - left, low - top };
    p.text = (UiRect){ left + TEXT_PAD, top + TEXT_PAD, p.said.w - 2.0f * TEXT_PAD - SCROLL_W,
                       p.said.h - 2.0f * TEXT_PAD };
    p.likes = talking_disposition() >= 0;
    p.bar = (UiRect){ split, top, LIST_W, fmaxf(BAR_H, uitext_line_height() + 2.0f) };
    const f32 button = uitext_line_height() + 2.0f * UISKIN_BUTTON_FRAME;
    p.goodbye = (UiRect){ split, low - button, LIST_W, button };
    const f32 list = p.likes ? top + p.bar.h + MARGIN * 0.5f : top;
    p.list = (UiRect){ split, list, LIST_W, p.goodbye.y - MARGIN * 0.5f - list };
    return p;
}

/* Whether topics can be asked about: not while they want an answer, nor once
 * they've said goodbye. */
static bool can_ask(void)
{
    const Talk *t = talking_talk();
    return !t->in_choice && !t->goodbye;
}

/* ---- the list ------------------------------------------------------------ */

static f32 list_text_width(const Panes *p)
{
    return p->list.w - 2.0f * UISKIN_BUTTON_FRAME;
}

static const char *topic_name(int place)
{
    return dialoguefile_title(talking_talk()->who.file, s_topics[place]);
}

static f32 topic_height(const Panes *p, int place)
{
    f32 w, h;
    uitext_size(topic_name(place), list_text_width(p), &w, &h);
    return h + 2.0f * ROW_PAD;
}

/* The topic at a height in the list, from its top; -1: none. */
static int topic_at(const Panes *p, f32 y)
{
    f32 at = -s_list_top;
    for (int i = 0; i < s_topic_count; i++) {
        const f32 h = topic_height(p, i);
        if (y >= at && y < at + h)
            return i;
        at += h;
    }
    return -1;
}

static void keep_focus_in_view(const Panes *p)
{
    f32 at = 0.0f, h = 0.0f, all = 0.0f;
    for (int i = 0; i < s_topic_count; i++) {
        const f32 one = topic_height(p, i);
        if (i < s_focus)
            at += one;
        if (i == s_focus)
            h = one;
        all += one;
    }
    if (s_focus < s_topic_count) {
        s_list_top = fminf(s_list_top, at);
        s_list_top = fmaxf(s_list_top, at + h - p->list.h);
    }
    s_list_top = fmaxf(0.0f, fminf(s_list_top, all - p->list.h));
}

/* ---- keeping up with the talk -------------------------------------------- */

static f32 scroll_most(const Panes *p)
{
    return fmaxf(0.0f, talkrows_height() - p->text.h);
}

static void scroll_to(const Panes *p, f32 y)
{
    s_scroll = fmaxf(0.0f, fminf(y, scroll_most(p)));
}

/* Something was said, or can be asked about now: the rows again, the topic
 * picked still picked, and what's new in view from its beginning. */
static void catch_up(const Panes *p)
{
    const uint32_t now = talking_changes();
    if (now == s_seen && s_line == uitext_line_height())
        return;
    const TalkLog *log = talking_log();
    const Talk *talk = talking_talk();
    const bool new_talk = s_talk != talking_number();
    const int picked = s_focus < s_topic_count ? s_topics[s_focus] : -1;
    int count;
    const u8 *known = talking_topics(&count);
    const int before = s_topic_count;
    s_topic_count = 0;
    for (int i = 0; i < talk->who.file->topic_count && i < TALK_TOPICS; i++)
        if ((known[i / 8] >> (i % 8) & 1) &&
            s_topic_count < (int)(sizeof s_topics / sizeof s_topics[0]))
            s_topics[s_topic_count++] = i;
    if (new_talk) {
        s_talk = talking_number();
        s_focus = 0;
        s_list_top = 0.0f;
    } else if (picked < 0) {
        s_focus = s_focus >= before ? s_topic_count : 0; /* Goodbye still, or there were none */
    } else {
        s_focus = s_focus < s_topic_count ? s_focus : s_topic_count;
        for (int i = 0; i < s_topic_count; i++)
            if (s_topics[i] == picked)
                s_focus = i;
    }
    s_choice = -1; /* one must be picked: none by a press too many */
    s_link = -1;
    talkrows_lay_out(talk->who.file, log, talk, goodbye_text(), can_ask() ? known : NULL,
                     p->text.w);
    const uint32_t added = log->changes - s_log_seen;
    if (added)
        scroll_to(p, talkrows_entry_y(added < (uint32_t)log->count ? log->count - (int)added : 0));
    else
        scroll_to(p, s_scroll);
    s_seen = now;
    s_log_seen = log->changes;
    s_line = uitext_line_height();
    keep_focus_in_view(p);
}

/* ---- the controller ------------------------------------------------------ */

/* The row of what was said under a point, with where in it. */
static const TalkRow *row_at(const Panes *p, f32 x, f32 y, f32 *in)
{
    if (!focus_at_rect(&p->text, x, y))
        return NULL;
    const f32 down = y - p->text.y + s_scroll;
    for (int i = 0; i < talkrows_count(); i++) {
        const TalkRow *r = talkrows_at(i);
        if (down >= r->y && down < r->y + uitext_line_height()) {
            *in = x - p->text.x;
            return r;
        }
    }
    return NULL;
}

/* What the pointer is on is picked; on anything else, what was picked still
 * is, as in the menus. */
static void point(const Panes *p, f32 x, f32 y)
{
    const Talk *t = talking_talk();
    f32 in;
    const TalkRow *row = row_at(p, x, y, &in);
    if (row && row->kind == ROW_CHOICE) {
        s_choice = row->choice;
        return;
    }
    if ((row && row->kind == ROW_GOODBYE) || (!t->in_choice && focus_at_rect(&p->goodbye, x, y))) {
        s_focus = s_topic_count;
        return;
    }
    for (int i = 0; row && can_ask() && i < row->links; i++) {
        const TalkRowLink *l = talkrows_link(row->first_link + i);
        const f32 start = uitext_part_width(row->text, l->start),
                  end = uitext_part_width(row->text, l->end);
        if (in >= start && in < end) {
            s_link = l->topic;
            return;
        }
    }
    if (can_ask() && focus_at_rect(&p->list, x, y)) {
        const int place = topic_at(p, y - p->list.y);
        s_focus = place >= 0 ? place : s_focus;
    }
}

/* Scrolls just as far as it takes to show all of a choice, or its beginning
 * if it's taller than the window. True: it had to. */
static bool show_choice(const Panes *p, int choice)
{
    f32 top = -1.0f, end = 0.0f;
    for (int i = 0; i < talkrows_count(); i++) {
        const TalkRow *r = talkrows_at(i);
        if (r->kind != ROW_CHOICE || r->choice != choice)
            continue;
        top = top < 0.0f ? r->y : top;
        end = r->y + uitext_line_height();
    }
    const f32 before = s_scroll;
    if (top >= 0.0f)
        scroll_to(p, fminf(top, fmaxf(s_scroll, end - p->text.h)));
    return fabsf(s_scroll - before) > 0.5f;
}

static void move(const Panes *p, int by)
{
    const Talk *t = talking_talk();
    if (t->choice_count) {
        s_choice += by;
        s_choice = s_choice < 0 ? 0 : s_choice >= t->choice_count ? t->choice_count - 1 : s_choice;
        show_choice(p, s_choice);
        return;
    }
    /* The topics and Goodbye, going round. */
    s_focus = (s_focus + by + s_topic_count + 1) % (s_topic_count + 1);
}

/* OpenMW's shoulder buttons: five at a time, stopping at the ends. */
static void jump(int by)
{
    s_focus += by * SHOULDER;
    s_focus = s_focus < 0 ? 0 : s_focus > s_topic_count ? s_topic_count : s_focus;
}

static void press(const Panes *p)
{
    const Talk *t = talking_talk();
    if (s_link >= 0) {
        talking_ask(s_link);
    } else if (t->goodbye) {
        talking_end();
    } else if (t->choice_count) {
        const int choice = t->choice_count == 1 ? 0 : s_choice;
        if (choice >= 0 && !show_choice(p, choice)) /* unseen, it's shown first */
            talking_choose(choice);
    } else if (s_focus >= s_topic_count) {
        talking_end();
    } else {
        talking_ask(s_topics[s_focus]);
    }
}

/* The second stick, where a controller has one: a Wii Remote's looking is
 * pointing. */
static f32 scroll_stick(void)
{
    const InputDevice d = input_last_device();
    return d == INPUT_DEVICE_GAMECUBE || d == INPUT_DEVICE_CLASSIC ? input_look_y() : 0.0f;
}

void talkview_init(void)
{
    s_ready = talkrows_init();
}

void talkview_update(void)
{
    if (!s_ready) {
        talking_end(); /* nothing to show it with */
        return;
    }
    if (loadscreen_active()) { /* what was said sent the player elsewhere */
        input_consume();
        return;
    }
    Panes p = panes();
    catch_up(&p);
    const Talk *t = talking_talk();
    f32 x, y;
    s_link = -1;
    if (menu_pointer(&x, &y))
        point(&p, x, y);
    if (menu_repeat(ACTION_UI_UP))
        move(&p, -1);
    if (menu_repeat(ACTION_UI_DOWN))
        move(&p, 1);
    if (!t->choice_count && menu_repeat(ACTION_TAB_PREV))
        jump(-1);
    if (!t->choice_count && menu_repeat(ACTION_TAB_NEXT))
        jump(1);
    const f32 page = floorf(p.text.h / uitext_line_height() - 1.0f) * uitext_line_height();
    f32 to = s_scroll - scroll_stick() * SCROLL_SPEED * video_elapsed_seconds();
    if (menu_repeat(ACTION_UI_LEFT))
        to -= page;
    if (menu_repeat(ACTION_UI_RIGHT))
        to += page;
    scroll_to(&p, to);
    keep_focus_in_view(&p);
    if (input_pressed(ACTION_ACTIVATE)) {
        press(&p);
    } else if ((input_pressed(ACTION_BACK) || input_pressed(ACTION_MENU)) &&
               (t->goodbye || (!t->in_choice && !t->choice_count))) {
        talking_end();
    }
    if (talking_is_open()) {
        p = panes();
        catch_up(&p); /* so that it's drawn as it is now */
    }
    input_consume(); /* the game doesn't see it */
}

/* ---- drawing ------------------------------------------------------------- */

static void draw_said(const Panes *p)
{
    static const UiColor k_colors[] = {
        [ROW_TITLE] = UI_HEADER,  [ROW_TEXT] = UI_NORMAL,    [ROW_MESSAGE] = UI_NOTIFY,
        [ROW_CHOICE] = UI_ANSWER, [ROW_GOODBYE] = UI_ANSWER,
    };
    const Talk *t = talking_talk();
    const f32 line = uitext_line_height();
    uiskin_box(p->said.x, p->said.y, p->said.w, p->said.h);
    for (int i = 0; i < talkrows_count(); i++) {
        const TalkRow *r = talkrows_at(i);
        const f32 y = r->y - s_scroll;
        if (y < -0.5f || y + line > p->text.h + 0.5f)
            continue; /* only whole rows */
        const bool picked =
            (r->kind == ROW_CHOICE && (r->choice == s_choice || t->choice_count == 1)) ||
            (r->kind == ROW_GOODBYE);
        const GXColor color = uitext_color(picked ? UI_ANSWER_OVER : k_colors[r->kind]);
        f32 x = p->text.x;
        size_t at = 0;
        for (int k = 0; k < r->links; k++) {
            const TalkRowLink *l = talkrows_link(r->first_link + k);
            x += uitext_draw_part(x, p->text.y + y, color, r->text + at, l->start - at);
            x += uitext_draw_part(x, p->text.y + y,
                                  uitext_color(l->topic == s_link ? UI_LINK_OVER : UI_LINK),
                                  r->text + l->start, (size_t)(l->end - l->start));
            at = l->end;
        }
        uitext_draw_part(x, p->text.y + y, color, r->text + at, r->length - at);
    }
    const f32 most = scroll_most(p);
    if (most <= 0.0f)
        return;
    const f32 bx = p->said.x + p->said.w - SCROLL_W - 4.0f, by = p->said.y + 4.0f,
              bh = p->said.h - 8.0f;
    const f32 h = fmaxf(16.0f, bh * p->text.h / talkrows_height());
    uiskin_box(bx, by, SCROLL_W, bh);
    draw2d_rect(bx + 2.0f, by + 2.0f + (bh - 4.0f - h) * s_scroll / most, SCROLL_W - 4.0f, h,
                uitext_color(UI_BORDER));
}

static void draw_liking(const Panes *p)
{
    const int likes = talking_disposition();
    const UiRect *b = &p->bar;
    uiskin_box(b->x, b->y, b->w, b->h);
    draw2d_rect(b->x + 2.0f, b->y + 2.0f, (b->w - 4.0f) * (f32)likes / 100.0f, b->h - 4.0f,
                uitext_color(UI_LIKING));
    char text[16];
    snprintf(text, sizeof text, "%d/100", likes);
    uitext_draw_centered(b->x + b->w * 0.5f, b->y + (b->h - uitext_line_height()) * 0.5f,
                         uitext_color(UI_NORMAL), text);
}

static void draw_topics(const Panes *p)
{
    const bool can = can_ask();
    f32 y = p->list.y - s_list_top;
    for (int i = 0; i < s_topic_count; i++) {
        const f32 h = topic_height(p, i);
        if (y >= p->list.y - 0.5f && y + h <= p->list.y + p->list.h + 0.5f) {
            const bool picked = can && i == s_focus && s_link < 0;
            if (picked)
                menu_draw_focus(p->list.x, y, p->list.w, h);
            uitext_draw(p->list.x + UISKIN_BUTTON_FRAME, y + ROW_PAD, list_text_width(p),
                        uitext_color(!can     ? UI_DISABLED
                                     : picked ? UI_OVER
                                              : UI_NORMAL),
                        topic_name(i));
        }
        y += h;
    }
}

static void draw_goodbye(const Panes *p)
{
    const Talk *t = talking_talk();
    const bool can = !t->in_choice || t->goodbye;
    const bool picked = can && (t->goodbye || s_focus >= s_topic_count);
    const UiRect *g = &p->goodbye;
    if (picked)
        menu_draw_focus(g->x, g->y, g->w, g->h);
    else
        uiskin_button(g->x, g->y, g->w, g->h);
    uitext_draw_centered(g->x + g->w * 0.5f, g->y + (g->h - uitext_line_height()) * 0.5f,
                         uitext_color(!can     ? UI_DISABLED
                                      : picked ? UI_OVER
                                               : UI_NORMAL),
                         goodbye_text());
}

void talkview_draw(void)
{
    if (!talking_is_open() || !s_ready || menu_is_open() || loadscreen_active())
        return;
    const Panes p = panes();
    catch_up(&p); /* the talk can have begun, or gone on, since its update */
    const Talk *t = talking_talk();
    uiskin_window(p.window.x, p.window.y, p.window.w, p.window.h);
    uiskin_caption(p.window.x + UISKIN_BORDER, p.window.y + UISKIN_BORDER,
                   p.window.w - 2.0f * UISKIN_BORDER, talking_name());
    draw_said(&p);
    if (p.likes)
        draw_liking(&p);
    draw_topics(&p);
    draw_goodbye(&p);
    MenuHint hints[5];
    int n = 0;
    const bool choosing = t->choice_count && !t->goodbye;
    const bool leaving = t->goodbye || s_focus >= s_topic_count;
    hints[n++] = (MenuHint){ ACTION_ACTIVATE, choosing ? "Answer" : leaving ? "" : "Ask" };
    if (!choosing && !t->in_choice)
        hints[n++] = (MenuHint){ ACTION_BACK, goodbye_text() };
    if (scroll_most(&p) > 0.0f) {
        hints[n++] = (MenuHint){ ACTION_UI_LEFT, "" };
        hints[n++] = (MenuHint){ ACTION_UI_RIGHT, "Scroll" };
    }
    hints[n] = (MenuHint){ ACTION_COUNT, NULL };
    menu_draw_hints(hints);
}

/* Whether all of a choice's rows are drawn (draw_said's rule). */
static bool in_sight(int choice)
{
    const Panes p = panes();
    int rows = 0;
    for (int i = 0; i < talkrows_count(); i++) {
        const TalkRow *r = talkrows_at(i);
        if (r->kind != ROW_CHOICE || r->choice != choice)
            continue;
        const f32 y = r->y - s_scroll;
        if (y < -0.5f || y + uitext_line_height() > p.text.h + 0.5f)
            return false;
        rows++;
    }
    return rows > 0;
}

const char *talkview_focus_text(void)
{
    if (!talking_is_open()) {
        s_focus_text[0] = '\0';
        return s_focus_text;
    }
    const Talk *t = talking_talk();
    const char *name = talking_name();
    if (t->goodbye)
        snprintf(s_focus_text, sizeof s_focus_text, "%s says goodbye", name);
    else if (t->choice_count)
        snprintf(s_focus_text, sizeof s_focus_text, "%s asks%s: %.90s", name,
                 s_choice < 0 || in_sight(s_choice) ? "" : ", out of sight",
                 s_choice >= 0          ? t->choices[s_choice].text
                 : t->choice_count == 1 ? t->choices[0].text
                                        : "nothing picked");
    else
        snprintf(s_focus_text, sizeof s_focus_text, "%s: %s", name,
                 s_link >= 0               ? dialoguefile_title(t->who.file, s_link)
                 : s_focus < s_topic_count ? topic_name(s_focus)
                                           : goodbye_text());
    return s_focus_text;
}
