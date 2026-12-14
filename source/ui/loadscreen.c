#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "core/arena.h"
#include "core/console.h"
#include "core/gamedata.h"
#include "core/log.h"
#include "core/mem2.h"
#include "gfx/draw2d.h"
#include "gfx/texture.h"
#include "gfx/video.h"
#include "ui/loadscreen.h"
#include "ui/uiskin.h"
#include "ui/uitext.h"

#define SPLASH_LIST      "pack/splash.txt"
#define SPLASH_WIDTH     640 /* the converter's size (tools/converter/splash.py) */
#define SPLASH_HEIGHT    480
#define MAX_SPLASHES     64
#define WALLPAPER_MS     5000.0f /* LoadingScreen::draw: another one every 5 s */
#define INITIAL_DELAY_MS 50.0f   /* needToDrawLoadingScreen: before the box shows */
#define PREVIEW_MS       3000.0f /* the splash command */

/* openmw_loading_screen.layout: the box is 300 x 48 (wider for longer
 * text: the text's width plus the 40 around it), 8 above the bottom; the
 * text 5 down; the bar 16 in from each side, 26 down, 6 tall. The 26 and
 * 48 are for its 16-pixel font: here the bar is 5 below the text and the
 * box 16 below the bar, so a taller menu font makes the box taller. */
#define BOX_MIN_WIDTH 300.0f
#define BOX_BOTTOM    8.0f
#define TEXT_TOP      5.0f
#define TEXT_PADDING  40.0f
#define BAR_INSET     16.0f
#define BAR_GAP       5.0f  /* text to bar */
#define BAR_BELOW     16.0f /* bar to the box's bottom */
#define BAR_HEIGHT    6.0f

/* "#{OMWEngine:LoadingInterior}" and LoadingExterior, in OpenMW's English. */
static const char k_label[] = "Loading Area";
/* MW_Progress_Loading_Small's colour (openmw_progress.skin.xml): 0 0.815 0.820. */
static const GXColor k_bar = { 0, 208, 209, 255 };
static const GXColor k_black = { 0, 0, 0, 255 };
static const GXColor k_white = { 255, 255, 255, 255 };

typedef enum Background { BG_BLACK, BG_SPLASH, BG_FRAME } Background;

static u8 *s_buffer; /* MEM2: a splash's file, or a copy of the EFB */
static u32 s_buffer_size;
static char *s_list; /* pack/splash.txt, from the heap: s_names point into it */
static const char *s_names[MAX_SPLASHES];
static int s_count;
static u32 s_random;

static GXTexObj s_texture;
static Background s_background = BG_BLACK;
static bool s_copied; /* the buffer holds a frame loadscreen_capture() took */
static int s_splash = -1;

static bool s_active, s_wallpaper, s_preview;
static bool s_capture_pending; /* splash frame: copy the EFB as the next draw starts */
static u64 s_on_at, s_wallpaper_at;
static bool s_box_shown;
static f32 s_fill;
static char s_last[96] = "none";

static f32 ms_since(u64 then)
{
    return (f32)ticks_to_microsecs(gettime() - then) / 1000.0f;
}

/* Misc::Rng::rollDice: 0 to n - 1 (xorshift, seeded from the clock). */
static int roll_dice(int n)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return (int)(s_random % (u32)n);
}

/* Reads splash i into the buffer and shows it; black if it can't. */
static void show_splash(int i)
{
    Arena arena;
    arena_init(&arena, "loadscreen", s_buffer, s_buffer_size);
    size_t size = 0;
    void *file = s_buffer ? gamedata_load(s_names[i], &arena, &size) : NULL;
    s_copied = false; /* the frame copy, if any, is gone */
    if (!file || !texture_init_gtx(&s_texture, file, size, NULL)) {
        log_warn("loadscreen", "%s couldn't be read or isn't a texture", s_names[i]);
        s_background = BG_BLACK;
        s_splash = -1;
        snprintf(s_last, sizeof s_last, "black");
        return;
    }
    GX_InvalidateTexAll(); /* texture_init_gtx clamps it: not a power of two */
    s_background = BG_SPLASH;
    s_splash = i;
    snprintf(s_last, sizeof s_last, "splash %s", s_names[i]);
    log_info("loadscreen", "splash %s", s_names[i]);
}

/* LoadingScreen::changeWallpaper: a random one (maybe the same again). */
static void change_wallpaper(void)
{
    s_wallpaper_at = gettime();
    if (s_count == 0) {
        s_background = BG_BLACK;
        snprintf(s_last, sizeof s_last, "black");
        return;
    }
    show_splash(roll_dice(s_count));
}

static bool contains(const char *text, const char *part)
{
    size_t len = strlen(part);
    for (; *text; text++)
        if (strncasecmp(text, part, len) == 0)
            return true;
    return false;
}

static void start_preview(bool wallpaper)
{
    s_active = s_preview = true;
    s_wallpaper = wallpaper;
    s_on_at = gettime();
    s_fill = 0.0f;
    s_box_shown = false;
}

static void cmd_splash(int argc, char **argv)
{
    if (s_active && !s_preview) {
        console_print("a place is loading: try again once it's in");
        return;
    }
    if (argc > 1 && strcasecmp(argv[1], "frame") == 0) {
        /* What a load in a game shows. The copy is taken as this frame's
         * loading screen draws, so the page's text is in it too. */
        start_preview(false);
        s_capture_pending = true;
        console_print("showing this view behind the loading box for 3 seconds");
        return;
    }
    if (s_count == 0) {
        console_print("no splash pictures in the pack (Data Files/Splash)");
        return;
    }
    int pick = -1;
    for (int i = 0; argc > 1 && i < s_count && pick < 0; i++)
        if (contains(s_names[i], argv[1]))
            pick = i;
    if (argc > 1 && pick < 0) {
        console_printf("no splash picture named like %s; there are %d:", argv[1], s_count);
        for (int i = 0; i < s_count; i++)
            console_print(s_names[i]);
        return;
    }
    start_preview(true);
    if (pick >= 0) {
        s_wallpaper_at = gettime();
        show_splash(pick);
    } else {
        change_wallpaper();
    }
    console_printf("showing %s for 3 seconds", s_splash >= 0 ? s_names[s_splash] : "nothing");
}

void loadscreen_init(void)
{
    s_random = (u32)gettime() | 1u;
    const GXRModeObj *mode = video_mode();
    u32 copy = GX_GetTexBufferSize(mode->fbWidth, mode->efbHeight, GX_TF_RGB565, GX_FALSE, 0);
    u32 splash = 32 + GX_GetTexBufferSize(SPLASH_WIDTH, SPLASH_HEIGHT, GX_TF_RGB565, GX_FALSE, 0);
    s_buffer_size = copy > splash ? copy : splash;
    s_buffer = mem2_take(s_buffer_size, "loading screen");
    if (!s_buffer)
        s_buffer_size = 0;

    size_t size = 0;
    s_list = gamedata_load_text(SPLASH_LIST, &size);
    char *line = s_list;
    while (line && *line && s_count < MAX_SPLASHES) {
        char *end = strchr(line, '\n');
        if (end)
            *end = '\0';
        if (*line)
            s_names[s_count++] = line;
        line = end ? end + 1 : line + strlen(line);
    }
    if (line && *line) /* the list goes on past MAX_SPLASHES */
        log_warn("loadscreen", "more than %d splash pictures in the pack: the rest aren't shown",
                 MAX_SPLASHES);
    log_info("loadscreen", "%d splash pictures%s", s_count,
             s_count ? "" : " (none in the pack: loading at start-up shows black)");
    console_add_command(
        "splash", "splash [name|frame] show a loading screen: a splash, or a game's", cmd_splash);
}

void loadscreen_capture(void)
{
    const GXRModeObj *mode = video_mode();
    u16 w = mode->fbWidth, h = mode->efbHeight;
    if (!s_buffer || GX_GetTexBufferSize(w, h, GX_TF_RGB565, GX_FALSE, 0) > s_buffer_size)
        return;
    GX_SetTexCopySrc(0, 0, w, h);
    GX_SetTexCopyDst(w, h, GX_TF_RGB565, GX_FALSE);
    GX_CopyTex(s_buffer, GX_TRUE);
    GX_PixModeSync(); /* the copy is in memory before anything draws with it */
    GX_InvalidateTexAll();
    /* One texel a pixel of the EFB, so no filtering. */
    GX_InitTexObj(&s_texture, s_buffer, w, h, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GX_InitTexObjFilterMode(&s_texture, GX_NEAR, GX_NEAR);
    s_copied = true;
    s_splash = -1;
}

void loadscreen_begin(bool wallpaper)
{
    if (s_active && !s_preview)
        return; /* nested: the one showing carries on */
    s_active = true;
    s_preview = false;
    s_wallpaper = wallpaper;
    s_on_at = gettime();
    s_fill = 0.0f;
    s_box_shown = false;
    if (wallpaper) {
        change_wallpaper();
    } else if (s_copied) {
        s_background = BG_FRAME;
        snprintf(s_last, sizeof s_last, "frame");
    } else {
        s_background = BG_BLACK;
        snprintf(s_last, sizeof s_last, "black");
    }
}

void loadscreen_progress(f32 fill)
{
    if (fill > s_fill)
        s_fill = fill > 1.0f ? 1.0f : fill;
}

void loadscreen_end(void)
{
    if (!s_active || s_preview)
        return;
    s_active = false;
    s_copied = false; /* a frame from before this load: never shown again */
    log_info("loadscreen", "done in %.0f ms", (double)ms_since(s_on_at));
}

bool loadscreen_active(void)
{
    return s_active && !s_preview;
}

const char *loadscreen_last(void)
{
    return s_last;
}

/* needToDrawLoadingScreen: in a game, the box waits 50 ms, and longer the
 * further the load got meanwhile (no point showing it when nearly done). */
static bool box_due(void)
{
    if (s_wallpaper || s_box_shown)
        return true;
    return ms_since(s_on_at) - s_fill * 100.0f >= INITIAL_DELAY_MS;
}

static void draw_background(void)
{
    f32 left = draw2d_left(), right = draw2d_right();
    draw2d_rect(left, 0.0f, right - left, UI_HEIGHT, k_black);
    if (s_background == BG_SPLASH) {
        /* 4:3 in the middle (BackgroundImage::adjustSize): black either
         * side in widescreen. */
        draw2d_bind_texture(&s_texture);
        draw2d_textured_rect(0.0f, 0.0f, UI_WIDTH, UI_HEIGHT, 0.0f, 0.0f, 1.0f, 1.0f, k_white);
    } else if (s_background == BG_FRAME) {
        /* The whole EFB, which is the whole canvas. */
        draw2d_bind_texture(&s_texture);
        draw2d_textured_rect(left, 0.0f, right - left, UI_HEIGHT, 0.0f, 0.0f, 1.0f, 1.0f, k_white);
    }
}

static void draw_box(void)
{
    f32 width = uitext_width(k_label) + TEXT_PADDING;
    if (width < BOX_MIN_WIDTH)
        width = BOX_MIN_WIDTH;
    f32 bar_top = TEXT_TOP + uitext_line_height() + BAR_GAP;
    f32 box_h = bar_top + BAR_HEIGHT + BAR_BELOW;
    f32 middle = UI_WIDTH * 0.5f;
    f32 x = middle - width * 0.5f, y = UI_HEIGHT - box_h - BOX_BOTTOM;
    uitext_panel(x, y, width, box_h);
    uitext_draw_centered(middle, y + TEXT_TOP, uitext_color(UI_NORMAL), k_label);
    /* LoadingScreen::updateProgressBar: the track grows from the left, at
     * most one short of the whole line. */
    f32 bar_x = x + BAR_INSET, bar_w = width - 2.0f * BAR_INSET;
    uiskin_box(bar_x - 2.0f, y + bar_top - 2.0f, bar_w + 4.0f, BAR_HEIGHT + 4.0f);
    f32 track = s_fill * bar_w;
    if (track > bar_w - 1.0f)
        track = bar_w - 1.0f;
    if (track >= 1.0f)
        draw2d_rect(bar_x, y + bar_top, track, BAR_HEIGHT, k_bar);
}

void loadscreen_draw(void)
{
    if (!s_active)
        return;
    if (s_preview && ms_since(s_on_at) >= PREVIEW_MS) {
        s_active = s_preview = false;
        s_copied = false;
        return;
    }
    if (s_capture_pending) {
        s_capture_pending = false;
        loadscreen_capture();
        s_background = s_copied ? BG_FRAME : BG_BLACK;
        snprintf(s_last, sizeof s_last, s_copied ? "frame" : "black");
    }
    if (s_wallpaper && ms_since(s_wallpaper_at) > WALLPAPER_MS)
        change_wallpaper();
    draw_background();
    if (box_due()) {
        s_box_shown = true;
        draw_box();
    }
}
