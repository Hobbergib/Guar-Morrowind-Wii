#include <malloc.h>
#include <string.h>

#include <gccore.h>

#include "core/framepace.h"
#include "core/frametime.h"
#include "core/log.h"
#include "core/settings.h"
#include "gfx/screenshot.h"
#include "gfx/video.h"

#define GP_FIFO_SIZE (256 * 1024)

static GXRModeObj s_mode; /* a copy: the picture's width changes (video.width) */
static GXRModeObj *s_rmode = &s_mode;
static void *s_xfb[2];
static u32 s_current_fb;
static void *s_gp_fifo;
static bool s_first_frame = true;
static bool s_widescreen;
static bool s_sharp_copy;
static void (*s_gpu_done_hook)(void);
static void (*s_meanwhile_hook)(void);

/* The world (the cell page) runs at video.world_fps, a whole number of
 * refreshes a frame, so frames come at an even pace; menus and the other
 * pages at the TV's rate. */
static int s_world_fps = 60;
/* The fail-safe: 60 fps that keeps missing drops to 30 (core/framepace.h). */
static bool s_fallback = true;
static FramePace s_pace;
static f32 s_last_frame_ms; /* the last frame's length (video_pace) */
/* A frame longer than this (a load's hitch) counts as this long, so nothing
 * jumps far in one step. */
#define ELAPSED_MAX_REFRESHES 6
/* How wide the 640-pixel picture is on the TV, in the video interface's
 * pixels (720 a line). libogc's modes show it 640 wide, about 91% of the
 * TV's picture (704), so everything looked narrower than the projection
 * drew it, and turning while looking down (a rotation on screen) wobbled.
 * 704 stretches it to the full picture, as the projection assumes. */
static int s_vi_width = 704;
static int s_applied_width;
static bool s_in_world;
static volatile u32 s_retraces; /* counted in the retrace interrupt */
static u32 s_last_shown;        /* s_retraces when the last frame was shown */

static void count_retrace(u32 count)
{
    s_retraces = count;
}

/* Configures the video interface for video.width, centered in the line. */
static void set_width(void)
{
    int width = s_vi_width & ~1;
    s_rmode->viWidth = (u16)width;
    s_rmode->viXOrigin = (u16)((VI_MAX_WIDTH_NTSC - width) / 2); /* 720 in every mode */
    VIDEO_Configure(s_rmode);
    s_applied_width = s_vi_width;
}

static void apply_copy_filter(void)
{
    GX_SetCopyFilter(s_rmode->aa, s_rmode->sample_pattern, s_sharp_copy ? GX_FALSE : GX_TRUE,
                     s_rmode->vfilter);
}

void video_init(void)
{
    VIDEO_Init();

    VIDEO_GetPreferredMode(&s_mode);
    s_widescreen = (CONF_GetAspectRatio() == CONF_ASPECT_16_9);

    /* Two external framebuffers: display one while GX copies into the other. */
    s_xfb[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(s_rmode));
    s_xfb[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(s_rmode));

    settings_add_int("video.world_fps", &s_world_fps, 20, 60,
                     "frames a second in the world (30: an even pace where 60 misses)");
    settings_add_bool("video.fallback_30", &s_fallback,
                      "drop to 30 fps while 60 keeps missing, back when there's room");
    settings_add_int("video.width", &s_vi_width, 640, 720,
                     "the picture's width on the TV (704: the full picture; 640: narrower)");
    framepace_init(&s_pace);
    VIDEO_SetPostRetraceCallback(count_retrace);
    set_width();
    VIDEO_SetNextFramebuffer(s_xfb[0]);
    VIDEO_SetBlack(TRUE); /* hide garbage until the first real frame */
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (s_rmode->viTVMode & VI_NON_INTERLACE)
        VIDEO_WaitVSync();

    /* The FIFO is where GX commands queue up for the GPU. */
    s_gp_fifo = memalign(32, GP_FIFO_SIZE);
    memset(s_gp_fifo, 0, GP_FIFO_SIZE);
    GX_Init(s_gp_fifo, GP_FIFO_SIZE);

    video_reset_clear_color();

    /* Default to sharp in progressive modes, filtered when interlaced. */
    s_sharp_copy = (s_rmode->viTVMode & VI_NON_INTERLACE) != 0;
    video_restore_state();

    GX_CopyDisp(s_xfb[s_current_fb], GX_TRUE);
}

void video_log_mode(void)
{
    bool progressive = (s_rmode->viTVMode & VI_PROGRESSIVE) != 0;
    log_info("video",
             "%d lines %s at %.0f Hz, %s; component cable %s, 480p in the Wii's settings %s",
             s_rmode->xfbHeight, progressive ? "progressive" : "interlaced", video_refresh_hz(),
             s_widescreen ? "16:9" : "4:3", VIDEO_HaveComponentCable() ? "yes" : "no",
             CONF_GetProgressiveScan() > 0 ? "on" : "off");
}

void video_restore_state(void)
{
    f32 yscale = GX_GetYScaleFactor(s_rmode->efbHeight, s_rmode->xfbHeight);
    u32 xfb_height = GX_SetDispCopyYScale(yscale);

    GX_SetViewport(0, 0, s_rmode->fbWidth, s_rmode->efbHeight, 0, 1);
    GX_SetScissor(0, 0, s_rmode->fbWidth, s_rmode->efbHeight);
    GX_SetDispCopySrc(0, 0, s_rmode->fbWidth, s_rmode->efbHeight);
    GX_SetDispCopyDst(s_rmode->fbWidth, xfb_height);
    apply_copy_filter();

    GX_SetFieldMode(s_rmode->field_rendering,
                    (s_rmode->viHeight == 2 * s_rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE);

    if (s_rmode->aa)
        GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
    else
        GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);

    GX_SetCullMode(GX_CULL_BACK);
    GX_SetDispCopyGamma(GX_GM_1_0);

    /* GX_Init()'s values for state nothing else sets: a stray command could
     * change it, and it would stay changed. */
    GX_SetClipMode(GX_CLIP_ENABLE);
    GX_SetCoPlanar(GX_DISABLE);
    GX_SetScissorBoxOffset(0, 0);
    GX_SetZTexture(GX_ZT_DISABLE, GX_TF_Z8, 0);
    GX_SetFieldMask(GX_ENABLE, GX_ENABLE);
    GX_SetDither(GX_ENABLE);
    GX_SetAlphaUpdate(GX_ENABLE);
    GX_SetDstAlpha(GX_DISABLE, 0);
    GX_SetNumIndStages(0);
    for (int stage = 0; stage < GX_MAX_TEVSTAGE; stage++)
        GX_SetTevDirect((u8)stage);
    GX_InvVtxCache();
    GX_InvalidateTexAll();
}

static const GXColor k_default_clear = { 0x1c, 0x16, 0x12, 0xff };

void video_set_clear_color(GXColor color)
{
    color.a = 0xff;
    GX_SetCopyClear(color, GX_MAX_Z24);
}

void video_reset_clear_color(void)
{
    video_set_clear_color(k_default_clear);
}

void video_begin_frame(void)
{
    GX_SetViewport(0, 0, s_rmode->fbWidth, s_rmode->efbHeight, 0, 1);
}

void video_end_frame(void)
{
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(s_xfb[s_current_fb], GX_TRUE);
    GX_SetDrawDone();
    if (s_meanwhile_hook)
        s_meanwhile_hook();
    frametime_cpu_done();
    GX_WaitDrawDone();

    frametime_gpu_done();
    if (s_gpu_done_hook)
        s_gpu_done_hook();
    screenshot_frame_done(s_xfb[s_current_fb], s_rmode->fbWidth, s_rmode->xfbHeight, s_widescreen);

    VIDEO_SetNextFramebuffer(s_xfb[s_current_fb]);
    if (s_first_frame) {
        VIDEO_SetBlack(FALSE);
        s_first_frame = false;
    }
    VIDEO_Flush();
    /* At least one refresh, and as many as the frame rate asks. */
    int refreshes = video_refreshes_per_frame();
    do
        VIDEO_WaitVSync();
    while ((u32)(s_retraces - s_last_shown) < (u32)refreshes);
    s_last_shown = s_retraces;
    if (s_vi_width != s_applied_width) {
        /* Just after a refresh, so the change lands between pictures. */
        set_width();
        VIDEO_SetNextFramebuffer(s_xfb[s_current_fb]);
        VIDEO_Flush();
        log_info("video", "the picture is %d of 720 pixels wide", s_vi_width & ~1);
    }

    s_current_fb ^= 1;
}

void video_set_in_world(bool in_world)
{
    s_in_world = in_world;
}

/* Refreshes a frame as video.world_fps asks, before the fail-safe. */
static int wanted_refreshes(void)
{
    int n = (int)(video_refresh_hz() / (f32)s_world_fps + 0.5f);
    return n < 1 ? 1 : n;
}

int video_refreshes_per_frame(void)
{
    if (!s_in_world)
        return 1;
    int n = wanted_refreshes();
    return n == 1 && s_pace.fallen_back ? 2 : n;
}

void video_pace(f32 busy_ms, f32 frame_ms)
{
    s_last_frame_ms = frame_ms;
    /* Only for 60 (or 50) fps in the world; anything else starts afresh. */
    if (!s_in_world || !s_fallback || wanted_refreshes() != 1 || frame_ms <= 0.0f) {
        framepace_init(&s_pace);
        return;
    }
    f32 refresh_ms = 1000.0f / video_refresh_hz();
    if (!framepace_update(&s_pace, busy_ms, refresh_ms, frame_ms / 1000.0f))
        return;
    if (s_pace.fallen_back)
        log_info("video",
                 "%.0f fps keeps missing: %.0f fps until there's room "
                 "(video.fallback_30)",
                 video_refresh_hz(), video_refresh_hz() / 2.0f);
    else
        log_info("video", "back to %.0f fps", video_refresh_hz());
}

bool video_fallen_back(void)
{
    return s_in_world && s_pace.fallen_back && wanted_refreshes() == 1;
}

f32 video_frame_seconds(void)
{
    return (f32)video_refreshes_per_frame() / video_refresh_hz();
}

f32 video_elapsed_seconds(void)
{
    /* Whole refreshes: a frame is on screen for a number of them, and the
     * timer's jitter shouldn't make movement jitter. */
    f32 refresh_ms = 1000.0f / video_refresh_hz();
    int shown = (int)(s_last_frame_ms / refresh_ms + 0.5f);
    int least = video_refreshes_per_frame();
    if (shown < least)
        shown = least;
    if (shown > ELAPSED_MAX_REFRESHES)
        shown = ELAPSED_MAX_REFRESHES;
    return (f32)shown / video_refresh_hz();
}

void video_set_meanwhile_hook(void (*hook)(void))
{
    s_meanwhile_hook = hook;
}

void video_set_gpu_done_hook(void (*hook)(void))
{
    s_gpu_done_hook = hook;
}

f32 video_refresh_hz(void)
{
    /* viTVMode packs the TV format in its upper bits (VI_TVMODE). */
    return (s_rmode->viTVMode >> 2) == VI_PAL ? 50.0f : 60.0f;
}

const GXRModeObj *video_mode(void)
{
    return s_rmode;
}

bool video_is_widescreen(void)
{
    return s_widescreen;
}

void video_set_sharp_copy(bool sharp)
{
    s_sharp_copy = sharp;
    apply_copy_filter();
}
