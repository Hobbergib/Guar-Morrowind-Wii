#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/settings.h"
#include "core/storage.h"
#include "game/journal.h"
#include "game/talking.h"
#include "gfx/font.h"
#include "gfx/screenshot.h"
#include "input/input.h"
#include "scene/actors.h"
#include "scene/autotest.h"
#include "scene/cellview.h"
#include "scene/gcl.h"
#include "scene/perfprobe.h"
#include "scene/player.h"
#include "ui/bookskin.h"
#include "ui/consolepad.h"
#include "ui/journalview.h"
#include "ui/loadscreen.h"
#include "ui/menu.h"
#include "ui/msgbox.h"
#include "ui/msgboxview.h"
#include "ui/talkview.h"
#include "ui/uitext.h"
#include "script/localscripts.h"
#include "script/scriptnames.h"
#include "world/cellslots.h"
#include "world/globals.h"
#include "world/worldstate.h"

#define SCRIPT_NAME   "autotest.txt"
#define SCRIPT_MAX    8192
#define LOADED_FRAMES 1800 /* "wait loaded" gives up after this (30 s) */
#define SHOT_FRAMES   1800 /* "shot" gives up on the picture being saved after this */
#define PERF_FRAMES   7200 /* "wait perf" gives up after this (2 minutes) */
#define PAD_FRAMES    600  /* "pad" gives up on the controller after this (10 s) */
#define UNTIL_FRAMES  5400 /* "wait at" and its like give up after this (90 s) */

static char s_script[SCRIPT_MAX];
static bool s_running, s_finished;
static char *s_next; /* the next line */
static int s_line;
static int s_wait;          /* frames left to wait */
static bool s_wait_loaded;  /* waiting for the cell */
static bool s_wait_arrived; /* ... for its loading screen to go */
static bool s_wait_shot;    /* waiting for a picture to be saved */
static bool s_wait_perf;    /* waiting for perf to finish */
static char s_until[96];    /* waiting for this to hold (object_does) */
static bool s_wait_pad;     /* waiting for a real controller to change... */
static u32 s_pad_before;    /* ...from this (input_controllers_state) */
static bool s_pads;         /* the real controllers count too ("pad") */
static char s_tap[48];      /* the button to let go of once it's seen down ("pad ... tap") */
static int s_stick_frames;  /* frames left holding the stick */
static f32 s_forward, s_side;
static bool s_hold; /* the stick stays where "stick" left it, with no frame count */
static u32 s_press; /* actions to press this frame, then let go */
static u32 s_held;  /* actions kept down ("hold") */
static bool s_release;
static int s_passed, s_failed;

static void result(bool ok, const char *what)
{
    if (ok) {
        s_passed++;
        log_info("autotest", "ok: %s (line %d)", what, s_line);
    } else {
        s_failed++;
        log_warn("autotest", "FAILED: %s (line %d)", what, s_line);
    }
}

static bool contains(const char *text, const char *part)
{
    size_t n = strlen(part);
    for (const char *p = text; *p; p++)
        if (strncasecmp(p, part, n) == 0)
            return true;
    return n == 0;
}

/* The action with this name; ACTION_COUNT if there's none. */
static InputAction action_named(const char *name)
{
    int a = 0;
    while (a < ACTION_COUNT && strcasecmp(name, input_action_name((InputAction)a)) != 0)
        a++;
    if (a == ACTION_COUNT)
        log_warn("autotest", "line %d: no action \"%s\" (input_action_name)", s_line, name);
    return (InputAction)a;
}

static void finish(void)
{
    if (s_finished)
        return;
    s_finished = true;
    log_info("autotest", "done: %d passed, %d failed", s_passed, s_failed);
}

/* The object of the active cells with this ID (the first): its cell, and its
 * index there in *ref. NULL if there's none. */
static const Cell *find_object(const char *id, u32 *ref)
{
    ScriptTarget t;
    if (!localscripts_find(id, &t))
        return NULL;
    CellSlot *cells[CELLSLOTS_ACTIVE];
    int n = cellview_active_cells(cells, CELLSLOTS_ACTIVE);
    for (int i = n - 1; i >= 0; i--) { /* a stray before its place in its own cell */
        const Cell *c = &cells[i]->cell;
        for (u32 r = 0; r < c->ref_count; r++)
            if (c->ref_ids[r].number == t.ref.number && c->ref_ids[r].file == t.ref.file) {
                *ref = r;
                return c;
            }
    }
    return NULL;
}

/* What "expect" and "wait" can say about an object. */
static bool about_object(const char *what)
{
    return strncmp(what, "at ", 3) == 0 || strncmp(what, "height ", 7) == 0 ||
           strncmp(what, "playing ", 8) == 0;
}

/* "at <x> <y> <z> <within> <id>": that object is that close to there now;
 * "height <low> <high> <id>": it's between those; "playing <group> <id>":
 * that creature or NPC plays that animation. What it looked for and found
 * goes to text. */
static bool object_does(const char *what, char *text, size_t size)
{
    char group[24];
    f32 want[3], within;
    int at = 0;
    u32 r;
    if (sscanf(what, "at %f %f %f %f %n", &want[0], &want[1], &want[2], &within, &at) == 4 && at) {
        const Cell *c = find_object(what + at, &r);
        WorldPlacement p = { 0 };
        f32 off = 0.0f;
        if (c)
            cell_ref_placement(c, r, &p);
        for (int k = 0; k < 3; k++)
            off += (p.pos[k] - want[k]) * (p.pos[k] - want[k]);
        snprintf(text, size, "%.40s at %.0f %.0f %.0f (%sat %.0f %.0f %.0f, %.0f away)", what + at,
                 want[0], want[1], want[2], c ? "" : "not found: ", p.pos[0], p.pos[1], p.pos[2],
                 sqrtf(off));
        return c && off <= within * within;
    }
    if (sscanf(what, "height %f %f %n", &want[0], &want[1], &at) == 2 && at) {
        const Cell *c = find_object(what + at, &r);
        WorldPlacement p = { 0 };
        if (c)
            cell_ref_placement(c, r, &p);
        snprintf(text, size, "%.40s between %.0f and %.0f up (%sat %.1f)", what + at, want[0],
                 want[1], c ? "" : "not found: ", p.pos[2]);
        return c && p.pos[2] >= want[0] && p.pos[2] <= want[1];
    }
    if (sscanf(what, "playing %23s %n", group, &at) == 1 && at) {
        const Cell *c = find_object(what + at, &r);
        const char *plays = c ? actors_playing(c, r) : "";
        snprintf(text, size, "%.40s playing %s (%s%s)", what + at, group, c ? "" : "not found",
                 plays);
        return strcasecmp(plays, group) == 0;
    }
    snprintf(text, size,
             "at <x> <y> <z> <within> <id>, height <low> <high> <id> or playing <group> <id> "
             "(\"%.60s\")",
             what);
    return false;
}

/* "book closed", "book <text>": what the journal's window is at; "book
 * drawn": all of its pictures are there; "page
 * <text>", "nopage <text>": whether that's on the two pages it's open at.
 * False: it's none of these. */
static bool expect_book(const char *what)
{
    static char s_text[4096];
    char text[320];
    if (strcmp(what, "book closed") == 0) {
        snprintf(text, sizeof text, "the journal's closed (\"%.80s\")", journalview_focus_text());
        result(!journalview_is_open(), text);
    } else if (strcmp(what, "book drawn") == 0) {
        snprintf(text, sizeof text, "the book has all its pictures (%d missing)",
                 bookskin_missing());
        result(bookskin_missing() == 0, text);
    } else if (strncmp(what, "book ", 5) == 0) {
        const char *focus = journalview_focus_text();
        snprintf(text, sizeof text, "the journal at \"%.60s\" (\"%.90s\")", what + 5, focus);
        result(focus[0] && contains(focus, what + 5), text);
    } else if (strncmp(what, "page ", 5) == 0 || strncmp(what, "nopage ", 7) == 0) {
        const bool want = what[0] == 'p';
        journalview_text(s_text, sizeof s_text);
        const char *of = what + (want ? 5 : 7);
        snprintf(text, sizeof text, "%s on the pages \"%.80s\" (\"%.160s\")",
                 want ? "reads" : "doesn't read", of, s_text);
        result(journalview_is_open() && contains(s_text, of) == want, text);
    } else {
        return false;
    }
    return true;
}

/* Whether a line on the console is this module's own (what it ran, what
 * held), or the rest of one: the console indents that by two. */
static bool own_line(int i)
{
    const char *line = console_output_line(i);
    if (i == 0 || strncmp(line, "  ", 2) != 0)
        return strncmp(line, "autotest: ", 10) == 0;
    const size_t word = strcspn(line + 2, " "); /* which didn't fit before it */
    return strlen(console_output_line(i - 1)) + 1 + word > CONSOLE_COLUMNS && own_line(i - 1);
}

/* "ask <text>": the answer with that in it, if there's one to give, or else
 * the topic called that. */
static void ask(const char *what)
{
    char text[160];
    const Talk *t = talking_is_open() ? talking_talk() : NULL;
    int count = 0, topic = -1, choice = -1;
    for (int i = 0; t && i < t->choice_count && choice < 0; i++)
        if (contains(t->choices[i].text, what))
            choice = i;
    if (t && !t->in_choice && !t->goodbye)
        topic = dialoguefile_topic(t->who.file, what);
    const uint8_t *topics = topic >= 0 ? talking_topics(&count) : NULL;
    const bool have = topics && (topics[topic / 8] >> (topic % 8) & 1);
    if (choice >= 0)
        talking_choose(choice);
    else if (have)
        talking_ask(topic);
    snprintf(text, sizeof text, "asked %.40s: \"%.60s\"", t ? talking_name() : "nobody", what);
    result(choice >= 0 || have, text);
}

/* "talk closed", "talk <text>": what the talk's window has picked; "told
 * <text>": one of the last things said in it; "topic <name>", "notopic
 * <name>": whether that can be asked about; "journal <quest> <index>". False:
 * it's none of these. */
static bool expect_talk(const char *what)
{
    char text[320];
    if (strcmp(what, "talk closed") == 0) {
        snprintf(text, sizeof text, "nobody's talking (\"%.80s\")", talkview_focus_text());
        result(!talking_is_open(), text);
    } else if (strncmp(what, "talk ", 5) == 0) {
        const char *focus = talkview_focus_text();
        snprintf(text, sizeof text, "the talk at \"%.60s\" (\"%.90s\")", what + 5, focus);
        result(focus[0] && contains(focus, what + 5), text);
    } else if (strncmp(what, "told ", 5) == 0) {
        const TalkLog *log = talking_is_open() ? talking_log() : NULL;
        const char *found = NULL, *last = "";
        for (int i = log ? log->count - 1 : -1; i >= 0 && i >= log->count - 4; i--) {
            const char *title = log->text + log->entries[i].title;
            const char *said = log->text + log->entries[i].text;
            last = i == log->count - 1 ? said : last;
            if (contains(said, what + 5) || contains(title, what + 5))
                found = said;
        }
        snprintf(text, sizeof text, "told \"%.80s\" (\"%.120s\")", what + 5, found ? found : last);
        result(found != NULL, text);
    } else if (strncmp(what, "topic ", 6) == 0 || strncmp(what, "notopic ", 8) == 0) {
        const bool want = what[0] == 't';
        const char *name = what + (want ? 6 : 8);
        int count = 0, topic = -1;
        const uint8_t *topics = talking_is_open() ? talking_topics(&count) : NULL;
        if (topics)
            topic = dialoguefile_topic(talking_talk()->who.file, name);
        const bool have = topic >= 0 && (topics[topic / 8] >> (topic % 8) & 1);
        snprintf(text, sizeof text, "%s about \"%.60s\" (%s; %d topics)",
                 want ? "can ask" : "can't ask", name, have ? "can" : "can't", count);
        result(topics && have == want, text);
    } else if (strncmp(what, "journal ", 8) == 0) {
        char quest[64];
        int want = 0;
        if (sscanf(what + 8, "%63s %d", quest, &want) != 2) {
            result(false, "expect journal <quest> <index>");
            return true;
        }
        const int q = journal_quest(quest), have = journal_index(q);
        snprintf(text, sizeof text, "the quest %.60s at %d (%s%d)", quest, want,
                 q < 0 ? "no such quest: " : "", have);
        result(q >= 0 && have == want, text);
    } else {
        return false;
    }
    return true;
}

static void expect(char *what)
{
    char text[320];
    if (expect_talk(what) || expect_book(what)) {
        ;
    } else if (about_object(what)) {
        bool ok = object_does(what, text, sizeof text);
        result(ok, text);
    } else if (strcmp(what, "standing") == 0) {
        result(player_on_ground(), "standing");
    } else if (strcmp(what, "airborne") == 0) {
        result(!player_on_ground(), "in the air");
    } else if (strncmp(what, "cell ", 5) == 0) {
        const char *label = cellview_label();
        snprintf(text, sizeof text, "in a cell named like \"%.60s\" (in \"%.100s\")", what + 5,
                 label);
        result(contains(label, what + 5), text);
    } else if (strcmp(what, "facing nothing") == 0) {
        char name[64], to[96];
        bool facing = cellview_facing(name, sizeof name, to, sizeof to);
        snprintf(text, sizeof text, "facing nothing (facing \"%.60s\")", facing ? name : "");
        result(!facing, text);
    } else if (strncmp(what, "facing ", 7) == 0) {
        char name[64], to[96];
        bool facing = cellview_facing(name, sizeof name, to, sizeof to);
        snprintf(text, sizeof text, "facing one like \"%.60s\" (\"%.60s\" to \"%.90s\")", what + 7,
                 facing ? name : "", facing ? to : "");
        result(facing && (contains(name, what + 7) || contains(to, what + 7)), text);
    } else if (strncmp(what, "message ", 8) == 0) {
        const char *message = cellview_message();
        snprintf(text, sizeof text, "the message \"%.60s\" (shown: \"%.90s\")", what + 8, message);
        result(contains(message, what + 8), text);
    } else if (strncmp(what, "reads ", 6) == 0) {
        /* by the main loop, which waits for them */
        const int want = atoi(what + 6), have = (int)gamedata_take_stats().reads;
        snprintf(text, sizeof text, "%d reads of the pack since the last log line (%d)", want,
                 have);
        result(have == want, text);
    } else if (strncmp(what, "loadscreen ", 11) == 0) {
        const char *last = loadscreen_last();
        snprintf(text, sizeof text, "the loading screen showed \"%.60s\" (\"%.90s\")", what + 11,
                 last);
        result(contains(last, what + 11), text);
    } else if (strncmp(what, "cells ", 6) == 0) {
        int want = atoi(what + 6), have = 0;
        for (int i = 0; i < CELLSLOTS_CELLS; i++)
            have += cellslots_slot(i)->state == SLOT_SHOWN;
        snprintf(text, sizeof text, "%d cells in (%d)", want, have);
        result(have == want, text);
    } else if (strncmp(what, "changes ", 8) == 0) {
        unsigned want = (unsigned)atoi(what + 8), have = (unsigned)worldstate_count();
        snprintf(text, sizeof text, "%u objects changed in the world state (%u)", want, have);
        result(have == want, text);
    } else if (strncmp(what, "near ", 5) == 0) {
        float x, y, z, within;
        guVector center, half;
        player_box(&center, &half);
        f32 fz = center.z - half.z;
        if (sscanf(what + 5, "%f %f %f %f", &x, &y, &z, &within) != 4) {
            result(false, "expect near <x> <y> <z> <within>");
            return;
        }
        f32 d = sqrtf((center.x - x) * (center.x - x) + (center.y - y) * (center.y - y) +
                      (fz - z) * (fz - z));
        snprintf(text, sizeof text, "near %.0f %.0f %.0f (at %.0f %.0f %.0f, %.0f away)", x, y, z,
                 center.x, center.y, fz, d);
        result(d <= within, text);
    } else if (strncmp(what, "eye ", 4) == 0) {
        float x, y, z, within;
        guVector center, half, eye;
        player_box(&center, &half);
        cellview_eye(&eye);
        f32 dx = eye.x - center.x, dy = eye.y - center.y, dz = eye.z - (center.z - half.z);
        if (sscanf(what + 4, "%f %f %f %f", &x, &y, &z, &within) != 4) {
            result(false, "expect eye <x> <y> <z> <within>");
            return;
        }
        f32 d = sqrtf((dx - x) * (dx - x) + (dy - y) * (dy - y) + (dz - z) * (dz - z));
        snprintf(text, sizeof text, "the eye at %.1f %.1f %.1f from the feet (at %.1f %.1f %.1f)",
                 x, y, z, dx, dy, dz);
        result(d <= within, text);
    } else if (strncmp(what, "in ", 3) == 0) {
        float lo[3], hi[3];
        guVector center, half;
        player_box(&center, &half);
        f32 at[3] = { center.x, center.y, center.z - half.z };
        if (sscanf(what + 3, "%f %f %f %f %f %f", &lo[0], &lo[1], &lo[2], &hi[0], &hi[1], &hi[2]) !=
            6) {
            result(false, "expect in <x0> <y0> <z0> <x1> <y1> <z1>");
            return;
        }
        bool inside = true;
        for (int i = 0; i < 3; i++)
            inside = inside && at[i] >= lo[i] && at[i] <= hi[i];
        snprintf(text, sizeof text, "in %.0f..%.0f, %.0f..%.0f, %.0f..%.0f (at %.1f %.1f %.1f)",
                 lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], at[0], at[1], at[2]);
        result(inside, text);
    } else if (strncmp(what, "font ", 5) == 0) {
        float want = (float)atof(what + 5);
        const Font *font = font_game();
        f32 have = font ? font_line_height(font) : 0.0f;
        snprintf(text, sizeof text, "the game's font, size %.0f (%s, size %.0f)", (double)want,
                 font ? "loaded" : "not loaded", (double)have);
        result(font && have == want, text);
    } else if (strncmp(what, "menufont ", 9) == 0) {
        /* "menufont <name> <size>": the menus' font, as ui.font names it
         * (or "game" when they fall back to the game's), and its line. */
        char want[32];
        float size = 0.0f;
        if (sscanf(what + 9, "%31s %f", want, &size) != 2) {
            result(false, "expect menufont <name> <size>");
            return;
        }
        const Font *font = font_menu();
        f32 have = font ? font_line_height(font) : 0.0f;
        snprintf(text, sizeof text, "the menus' font %s, size %.0f (%s, size %.0f)", want,
                 (double)size, font_menu_name(), (double)have);
        result(strcmp(font_menu_name(), want) == 0 && have == size, text);
    } else if (strncmp(what, "triangles ", 10) == 0) {
        /* "triangles <n>": the shown placed objects' triangles in the 3x3
         * (what makes a heavy place) */
        unsigned want = (unsigned)strtoul(what + 10, NULL, 10);
        unsigned have = (unsigned)cellview_3x3_triangles();
        snprintf(text, sizeof text, "%u triangles shown in the 3x3 (%u)", want, have);
        result(have == want, text);
    } else if (strncmp(what, "uicolor ", 8) == 0) {
        /* "uicolor <name> <r> <g> <b>": a menu colour (pack/fontcolors.txt) */
        static const char *const names[] = { "normal", "over", "pressed", "header", "disabled" };
        char want[16];
        unsigned r, g, b;
        if (sscanf(what + 8, "%15s %u %u %u", want, &r, &g, &b) != 4) {
            result(false, "expect uicolor <name> <r> <g> <b>");
            return;
        }
        int which = -1;
        for (int i = 0; i < 5; i++)
            if (strcmp(want, names[i]) == 0)
                which = i; /* UiColor's order */
        GXColor have = which >= 0 ? uitext_color((UiColor)which) : (GXColor){ 0, 0, 0, 0 };
        snprintf(text, sizeof text, "the menus' %s colour %u %u %u (%u %u %u)", want, r, g, b,
                 have.r, have.g, have.b);
        result(which >= 0 && have.r == r && have.g == g && have.b == b, text);
    } else if (strncmp(what, "textwidth ", 10) == 0) {
        char *rest;
        float want = strtof(what + 10, &rest);
        while (*rest == ' ')
            rest++;
        const Font *font = font_game();
        float have = font ? font_text_width(font, rest) : 0.0f;
        snprintf(text, sizeof text, "\"%.60s\" %.0f wide in the game's font (%.1f)", rest,
                 (double)want, (double)have);
        result(font && have == want, text);
    } else if (strncmp(what, "global ", 7) == 0) {
        /* "global <name> <value> [within]", or "global <name> above <value>" */
        char name[64];
        float want, within = -1.0f;
        bool above = sscanf(what + 7, "%63s above %f", name, &want) == 2;
        if (!above && sscanf(what + 7, "%63s %f %f", name, &want, &within) < 2) {
            result(false, "expect global <name> <value> [within] (or above <value>)");
            return;
        }
        char type = globals_type(name);
        float have = type == 'f' ? globals_get_float(name) : (float)globals_get_int(name);
        if (within < 0.0f)
            within = 1e-4f * fmaxf(1.0f, fabsf(want));
        snprintf(text, sizeof text, "global %.60s is %s%g (%s %g)", name, above ? "above " : "",
                 (double)want, type == ' ' ? "no such global," : "it's", (double)have);
        result(type != ' ' && (above ? have > want : fabsf(have - want) <= within), text);
    } else if (strncmp(what, "missing ", 8) == 0) {
        /* "missing <function> <count>": scripts it stopped (script/scriptnames.h) */
        char name[64];
        unsigned want = 0, have = 0;
        if (sscanf(what + 8, "%63s %u", name, &want) != 2) {
            result(false, "expect missing <function> <count>");
            return;
        }
        ScriptMissing m[SCRIPTNAMES_MISSING];
        int n = scriptnames_missing(m, SCRIPTNAMES_MISSING);
        for (int i = 0; i < n; i++) {
            const char *found = scriptnames_find(m[i].segment, m[i].opcode);
            if (found && strcasecmp(found, name) == 0)
                have += m[i].count; /* its forms: on an object (->) and not */
        }
        snprintf(text, sizeof text, "scripts stopped at %.60s: %u (%u)", name, want, have);
        result(have == want, text);
    } else if (strncmp(what, "console ", 8) == 0) {
        /* one of the console's last lines (what the last command printed) */
        const char *want = what + 8, *found = NULL;
        int count = console_output_count();
        for (int i = count - 1; i >= 0 && i >= count - 8 && !found; i--)
            if (!own_line(i) && strstr(console_output_line(i), want))
                found = console_output_line(i);
        snprintf(text, sizeof text, "the console says \"%.60s\" (\"%.80s\")", want,
                 found   ? found
                 : count ? console_output_line(count - 1)
                         : "");
        result(found != NULL, text);
    } else if (strncmp(what, "scrolled ", 9) == 0) {
        /* "scrolled <n>": the console scrolled back at least n lines (0:
         * not at all) */
        int want = atoi(what + 9);
        int have = console_output_count() - console_output_end();
        snprintf(text, sizeof text, "the console scrolled back %s%d lines (%d)",
                 want > 0 ? "at least " : "", want, have);
        result(want > 0 ? have >= want : have == 0, text);
    } else if (strncmp(what, "said ", 5) == 0) {
        /* "said <count> <text>": how many of the console's kept lines have it */
        int want = 0, at = 0, have = 0;
        if (sscanf(what + 5, "%d %n", &want, &at) != 1 || at == 0) {
            result(false, "expect said <count> <text>");
            return;
        }
        for (int i = 0; i < console_output_count(); i++)
            if (strstr(console_output_line(i), what + 5 + at))
                have++;
        snprintf(text, sizeof text, "the console said \"%.60s\" %d times (%d)", what + 5 + at, want,
                 have);
        result(have == want, text);
    } else if (strncmp(what, "drawn ", 6) == 0) {
        /* "drawn <x> <y> <z> <within> <id>": how much its matrix scales the
         * model along each of the model's axes (an NPC: its scale times its
         * race's weight, weight, height) */
        float want[3], within;
        int at = 0;
        if (sscanf(what + 6, "%f %f %f %f %n", &want[0], &want[1], &want[2], &within, &at) != 4 ||
            at == 0) {
            result(false, "expect drawn <x> <y> <z> <within> <id>");
            return;
        }
        const char *id = what + 6 + at;
        u32 r;
        const Cell *c = find_object(id, &r);
        const GclRef *ref = c ? &c->refs[r] : NULL;
        f32 have[3] = { 0.0f, 0.0f, 0.0f };
        bool ok = ref != NULL;
        for (int k = 0; ref && k < 3; k++) {
            const f32(*m)[4] = ref->matrix;
            have[k] = sqrtf(m[0][k] * m[0][k] + m[1][k] * m[1][k] + m[2][k] * m[2][k]);
            ok = ok && fabsf(have[k] - want[k]) <= within;
        }
        snprintf(text, sizeof text, "%.40s drawn at %.3f %.3f %.3f (%s%.3f %.3f %.3f)", id, want[0],
                 want[1], want[2], ref ? "" : "not found: ", have[0], have[1], have[2]);
        result(ok, text);
    } else if (strncmp(what, "gone ", 5) == 0) {
        /* not in the active cells (moved to another cell, deleted) */
        ScriptTarget t;
        bool found = localscripts_find(what + 5, &t);
        snprintf(text, sizeof text, "%.60s gone from the active cells (%s)", what + 5,
                 found ? "still here" : "gone");
        result(!found, text);
    } else if (strncmp(what, "disabled ", 9) == 0 || strncmp(what, "enabled ", 8) == 0) {
        bool want_disabled = what[0] == 'd';
        const char *id = what + (want_disabled ? 9 : 8);
        ScriptTarget t;
        bool found = localscripts_find(id, &t);
        const WorldChange *change = found ? worldstate_find(t.ref) : NULL;
        bool is_disabled = change && (change->flags & WS_DISABLED);
        snprintf(text, sizeof text, "%.60s %s (%s)", id, want_disabled ? "disabled" : "enabled",
                 !found        ? "not in the active cells"
                 : is_disabled ? "disabled"
                               : "enabled");
        result(found && is_disabled == want_disabled, text);
    } else if (strcmp(what, "pad closed") == 0) {
        snprintf(text, sizeof text, "the console's keyboard closed (\"%.80s\")",
                 consolepad_focus_text());
        result(!consolepad_is_open(), text);
    } else if (strncmp(what, "pad ", 4) == 0) {
        /* the on-screen keyboard's focused key, exactly */
        char want[80];
        snprintf(want, sizeof want, "Console keys: %s", what + 4);
        const char *focus = consolepad_focus_text();
        snprintf(text, sizeof text, "the console's keyboard at \"%.40s\" (\"%.60s\")", what + 4,
                 focus);
        result(strcmp(focus, want) == 0, text);
    } else if (strncmp(what, "input ", 6) == 0) {
        snprintf(text, sizeof text, "the console's line is \"%.60s\" (\"%.60s\")", what + 6,
                 console_input());
        result(strcmp(console_input(), what + 6) == 0, text);
    } else if (strcmp(what, "held nothing") == 0) {
        int held = 0;
        while (held < ACTION_COUNT && !input_held((InputAction)held))
            held++;
        snprintf(text, sizeof text, "no action's button down (\"%s\")",
                 held < ACTION_COUNT ? input_action_name((InputAction)held) : "");
        result(held == ACTION_COUNT, text);
    } else if (strncmp(what, "held ", 5) == 0) {
        InputAction a = action_named(what + 5);
        snprintf(text, sizeof text, "the button for %.40s down", what + 5);
        result(a < ACTION_COUNT && input_held(a), text);
    } else if (strncmp(what, "button ", 7) == 0) {
        /* what prompts call an action's button, on the controller last used */
        char action[32] = "", want[16] = "";
        sscanf(what + 7, "%31s %15s", action, want);
        InputAction a = action_named(action);
        const char *have = input_button_name(input_last_device(), a);
        snprintf(text, sizeof text, "%s's button is \"%s\" (\"%s\" on the %s)", action, want, have,
                 input_device_name(input_last_device()));
        result(strcmp(have, want) == 0, text);
    } else if (strcmp(what, "msgbox closed") == 0) {
        snprintf(text, sizeof text, "no message box open (\"%.80s\")", msgboxview_focus_text());
        result(!msgbox_is_open(), text);
    } else if (strncmp(what, "msgbox ", 7) == 0) {
        /* the open message box's focused button, exactly */
        char want[96];
        snprintf(want, sizeof want, "Message box: %s", what + 7);
        const char *focus = msgboxview_focus_text();
        snprintf(text, sizeof text, "the message box at \"%.40s\" (\"%.60s\")", what + 7, focus);
        result(strcmp(focus, want) == 0, text);
    } else if (strcmp(what, "menu closed") == 0) {
        snprintf(text, sizeof text, "no menu open (\"%.100s\")", menu_focus_text());
        result(!menu_is_open(), text);
    } else if (strncmp(what, "menu ", 5) == 0) {
        const char *focus = menu_focus_text();
        snprintf(text, sizeof text, "the menu at \"%.60s\" (at \"%.100s\")", what + 5, focus);
        result(contains(focus, what + 5), text);
    } else if (strncmp(what, "setting ", 8) == 0) {
        char key[64], want[32], have[32] = "";
        if (sscanf(what + 8, "%63s %31s", key, want) != 2) {
            result(false, "expect setting <key> <value>");
            return;
        }
        const Setting *setting = settings_find(key);
        if (setting)
            settings_format(setting, have, sizeof have);
        snprintf(text, sizeof text, "%.60s is %.30s (%.30s)", key, want,
                 setting ? have : "no such setting");
        result(setting && strcmp(have, want) == 0, text);
    } else {
        snprintf(text, sizeof text, "a known expectation (\"%.60s\")", what);
        result(false, text);
    }
}

/* Asks tools/autotest.py, which reads the log, to do this with one of
 * Dolphin's controllers, and waits until the game sees it. */
static void work_pad(const char *what)
{
    log_info("autotest", "pad %s (line %d)", what, s_line);
    s_pads = s_wait_pad = true;
    s_pad_before = input_controllers_state();
    s_wait = PAD_FRAMES;
}

/* Runs one line; false if it makes the script wait. */
static bool run_line(char *line)
{
    while (isspace((unsigned char)*line))
        line++;
    size_t len = strlen(line);
    while (len && isspace((unsigned char)line[len - 1]))
        line[--len] = '\0';
    if (!*line || *line == '#')
        return true;
    if (strncmp(line, "run ", 4) == 0) {
        log_info("autotest", "run %s (line %d)", line + 4, s_line);
        console_run(line + 4);
    } else if (strcmp(line, "wait loaded") == 0) {
        s_wait_loaded = true;
        s_wait = LOADED_FRAMES;
        return false;
    } else if (strcmp(line, "wait arrived") == 0) {
        s_wait_arrived = true;
        s_wait = LOADED_FRAMES;
        return false;
    } else if (strcmp(line, "wait perf") == 0) {
        s_wait_perf = true;
        s_wait = PERF_FRAMES;
        return false;
    } else if (strncmp(line, "wait ", 5) == 0 && about_object(line + 5)) {
        snprintf(s_until, sizeof s_until, "%s", line + 5);
        s_wait = UNTIL_FRAMES;
        return false;
    } else if (strncmp(line, "wait ", 5) == 0) {
        s_wait = atoi(line + 5);
        return s_wait <= 0;
    } else if (strncmp(line, "view ", 5) == 0) {
        float yaw = 0.0f, pitch = 0.0f;
        sscanf(line + 5, "%f %f", &yaw, &pitch);
        cellview_set_view(yaw * (f32)M_PI / 180.0f, pitch * (f32)M_PI / 180.0f);
    } else if (strncmp(line, "stick ", 6) == 0) {
        float forward = 0.0f, side = 0.0f;
        int frames = 0;
        int n = sscanf(line + 6, "%f %f %d", &forward, &side, &frames);
        s_forward = forward;
        s_side = side;
        s_hold = n == 2 && (forward != 0.0f || side != 0.0f);
        s_stick_frames = n == 3 ? frames : 0;
        return s_stick_frames <= 0;
    } else if (strncmp(line, "device ", 7) == 0) {
        static const char *const k_devices[] = { "none", "gamecube", "wiimote", "nunchuk",
                                                 "classic" };
        for (int d = 0; d < (int)(sizeof k_devices / sizeof k_devices[0]); d++)
            if (strcasecmp(line + 7, k_devices[d]) == 0) {
                input_override_device((InputDevice)d);
                return true;
            }
        log_warn("autotest", "line %d: no device \"%s\"", s_line, line + 7);
    } else if (strncmp(line, "press ", 6) == 0) {
        InputAction a = action_named(line + 6);
        if (a < ACTION_COUNT) {
            s_press = 1u << a;
            return false;
        }
    } else if (strcasecmp(line, "hold none") == 0) {
        s_held = 0;
    } else if (strncmp(line, "hold ", 5) == 0) {
        InputAction a = action_named(line + 5);
        if (a < ACTION_COUNT)
            s_held |= 1u << a;
    } else if (strncmp(line, "pad ", 4) == 0) {
        char pad[16] = "", what[16] = "", button[16] = "";
        if (sscanf(line + 4, "%15s %15s %15s", pad, what, button) == 3 &&
            strcmp(what, "tap") == 0) {
            char press[48];
            snprintf(press, sizeof press, "%s press %s", pad, button);
            snprintf(s_tap, sizeof s_tap, "%s release %s", pad, button);
            work_pad(press);
        } else {
            work_pad(line + 4);
            if (strcmp(what, "point") == 0) { /* it glides there: "wait" for it */
                s_wait_pad = false;
                s_wait = 0;
            }
        }
        return !s_wait_pad;
    } else if (strncmp(line, "ask ", 4) == 0) {
        ask(line + 4);
    } else if (strncmp(line, "expect ", 7) == 0) {
        expect(line + 7);
    } else if (strncmp(line, "shot ", 5) == 0) {
        log_info("autotest", "shot %s (line %d)", line + 5, s_line);
        screenshot_request_as_is(line + 5);
        s_wait_shot = true;
        s_wait = SHOT_FRAMES;
        return false;
    } else if (strncmp(line, "log ", 4) == 0) {
        log_info("autotest", "%s", line + 4);
        gamedata_take_stats(); /* "expect reads" counts from here */
    } else if (strncmp(line, "print ", 6) == 0) {
        int count = console_output_count(), first = count - atoi(line + 6);
        for (int i = first < 0 ? 0 : first; i < count; i++)
            log_quiet("console", "%s", console_output_line(i));
    } else if (strcmp(line, "exit") == 0) {
        finish();
        return false;
    } else {
        char text[96];
        snprintf(text, sizeof text, "a known command (\"%.60s\")", line);
        result(false, text);
    }
    return true;
}

void autotest_init(void)
{
    if (!storage_read_text(SCRIPT_NAME, s_script, sizeof s_script - 1)) {
        char path[256];
        struct stat st;
        if (storage_path(path, sizeof path, SCRIPT_NAME) && stat(path, &st) == 0)
            log_warn("autotest", "%s isn't run: it's %ld bytes (at most %d) or unreadable",
                     SCRIPT_NAME, (long)st.st_size, SCRIPT_MAX - 2);
        return;
    }
    s_script[sizeof s_script - 1] = '\0';
    s_running = true;
    s_next = s_script;
    log_info("autotest", "running %s: the controller is ignored until it ends", SCRIPT_NAME);
}

void autotest_frame(void)
{
    if (!s_running || s_finished)
        return;
    u32 actions = 0;
    if (s_release) {
        s_release = false; /* a frame with the button up after a press */
    } else if (s_press) {
        actions = s_press;
        s_press = 0;
        s_release = true;
    }
    f32 forward = 0.0f, side = 0.0f;
    if (s_stick_frames > 0 || s_hold) {
        forward = s_forward;
        side = s_side;
        if (s_stick_frames > 0)
            s_stick_frames--;
    }
    actions |= s_held;
    /* After a "pad", the real controllers count whenever this isn't pressing
     * anything itself. */
    if (!s_pads || actions || forward != 0.0f || side != 0.0f)
        input_override(side, forward, 0.0f, 0.0f, actions);

    if (s_wait_pad) {
        if (input_controllers_state() == s_pad_before && --s_wait > 0)
            return;
        if (input_controllers_state() == s_pad_before)
            result(false, "the controller answered in time");
        s_wait_pad = false;
        s_wait = 0;
        if (s_tap[0]) {
            work_pad(s_tap);
            s_tap[0] = '\0';
            return;
        }
    }
    if (s_wait_arrived) {
        if (cellview_in_world() || --s_wait <= 0) {
            if (!cellview_in_world())
                result(false, "arrived in time");
            s_wait_arrived = false;
            s_wait = 0;
        } else {
            return;
        }
    }
    if (s_wait_loaded) {
        if (!cellview_busy() && player_on_ground()) {
            s_wait_loaded = false;
            s_wait = 0;
        } else if (--s_wait <= 0) {
            s_wait_loaded = false;
            result(false, "loaded in time");
        }
        return;
    }
    if (s_until[0]) {
        char text[320];
        bool ok = object_does(s_until, text, sizeof text);
        if (!ok && --s_wait > 0)
            return;
        result(ok, text);
        s_until[0] = '\0';
        s_wait = 0;
    }
    if (s_wait_shot) {
        if (!screenshot_busy()) {
            s_wait_shot = false;
            s_wait = 0;
        } else if (--s_wait <= 0) {
            s_wait_shot = false;
            result(false, "the picture saved in time");
        }
        return;
    }
    if (s_wait_perf) {
        if (!perfprobe_busy()) {
            s_wait_perf = false;
            s_wait = 0;
        } else if (--s_wait <= 0) {
            s_wait_perf = false;
            result(false, "perf finished in time");
        }
        return;
    }
    if (s_wait > 0) {
        s_wait--;
        return;
    }
    if (s_stick_frames > 0 || s_press || s_release)
        return;
    while (s_next && *s_next && !s_finished) {
        char *line = s_next;
        char *end = strchr(line, '\n');
        if (end) {
            *end = '\0';
            s_next = end + 1;
        } else {
            s_next = line + strlen(line);
        }
        s_line++;
        if (!run_line(line))
            return;
    }
    finish();
}

bool autotest_finished(void)
{
    return s_finished;
}
