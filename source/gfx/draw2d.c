#include <gccore.h>
#include <math.h>

#include "gfx/draw2d.h"
#include "gfx/video.h"

static f32 s_extra_x;
static f32 s_pixel_w = 1.0f, s_pixel_h = 1.0f; /* a framebuffer pixel, in canvas units */

/* Which GX setup is loaded, so switching only happens when needed. */
typedef enum Draw2dMode {
    MODE_NONE,
    MODE_COLOR,   /* vertex color only (VTXFMT0) */
    MODE_TEXTURE, /* texture times vertex color (VTXFMT1) */
    MODE_COMPACT, /* the same, in 16-bit positions and 8-bit coordinates (VTXFMT4) */
} Draw2dMode;

/* Vertex format 4: positions in eighths of a canvas unit (16 bits, 3 of
 * them fractional, so text can sit on the framebuffer's pixel grid, which
 * isn't whole units in widescreen) and 8-bit texture coordinates in 128ths,
 * for text: 10 bytes a vertex instead of 20. (Models use format 2, the land
 * 3.) */
#define COMPACT_VTXFMT  GX_VTXFMT4
#define COMPACT_EIGHTHS 3 /* fractional bits */
_Static_assert(1 << COMPACT_EIGHTHS == DRAW2D_EIGHTHS, "draw2d.h's unit");

static Draw2dMode s_mode;

static void use_color_mode(void)
{
    if (s_mode == MODE_COLOR)
        return;
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetNumTexGens(0);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    s_mode = MODE_COLOR;
}

/* Counted per frame; the previous frame's count is what the overlay shows. */
static u32 s_draw_calls, s_last_draw_calls;

u32 draw2d_draw_calls(void)
{
    return s_last_draw_calls;
}

void draw2d_begin(void)
{
    s_last_draw_calls = s_draw_calls;
    s_draw_calls = 0;

    /* In 16:9 the same 480 lines span a wider area, so widen the canvas. */
    s_extra_x = video_is_widescreen() ? (UI_HEIGHT * 16.0f / 9.0f - UI_WIDTH) * 0.5f : 0.0f;
    const GXRModeObj *mode = video_mode();
    s_pixel_w = (UI_WIDTH + 2.0f * s_extra_x) / (f32)mode->fbWidth;
    s_pixel_h = UI_HEIGHT / (f32)mode->efbHeight;

    Mtx44 proj;
    guOrtho(proj, 0.0f, UI_HEIGHT, -s_extra_x, UI_WIDTH + s_extra_x, 0.0f, 1.0f);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);

    Mtx model;
    guMtxIdentity(model);
    GX_LoadPosMtxImm(model, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);

    /* Vertex format 0: 2D float position + RGBA8 color.
     * Vertex format 1: the same plus float texture coordinates. */
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetVtxAttrFmt(COMPACT_VTXFMT, GX_VA_POS, GX_POS_XY, GX_S16, COMPACT_EIGHTHS);
    GX_SetVtxAttrFmt(COMPACT_VTXFMT, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(COMPACT_VTXFMT, GX_VA_TEX0, GX_TEX_ST, GX_U8, 7);

    /* Vertex color, unlit, feeding a single TEV stage. */
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetNumTevStages(1);
    s_mode = MODE_NONE;
    use_color_mode();

    GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    GX_SetCullMode(GX_CULL_NONE);
}

f32 draw2d_left(void)
{
    return -s_extra_x;
}

f32 draw2d_right(void)
{
    return UI_WIDTH + s_extra_x;
}

f32 draw2d_pixel_width(void)
{
    return s_pixel_w;
}

f32 draw2d_pixel_height(void)
{
    return s_pixel_h;
}

f32 draw2d_snap_x(f32 x)
{
    return floorf((x + s_extra_x) / s_pixel_w + 0.5f) * s_pixel_w - s_extra_x;
}

f32 draw2d_snap_y(f32 y)
{
    return floorf(y / s_pixel_h + 0.5f) * s_pixel_h;
}

void draw2d_rect(f32 x, f32 y, f32 w, f32 h, GXColor c)
{
    use_color_mode();
    s_draw_calls++;
    GX_Begin(GX_QUADS, GX_VTXFMT0, 4);
    GX_Position2f32(x, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x + w, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x + w, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_End();
}

bool draw2d_rects_begin(int count)
{
    if (count <= 0)
        return false;
    use_color_mode();
    s_draw_calls++;
    GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(4 * count));
    return true;
}

void draw2d_rects_quad(f32 x, f32 y, f32 w, f32 h, GXColor c)
{
    GX_Position2f32(x, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x + w, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x + w, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_Position2f32(x, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
}

void draw2d_rects_end(void)
{
    GX_End();
}

void draw2d_rect_outline(f32 x, f32 y, f32 w, f32 h, f32 t, GXColor c)
{
    const f32 side = fmaxf(t, s_pixel_w);                 /* thinner, it falls between two pixels */
    draw2d_rect(x, y, w, t, c);                           /* top */
    draw2d_rect(x, y + h - t, w, t, c);                   /* bottom */
    draw2d_rect(x, y + t, side, h - 2 * t, c);            /* left */
    draw2d_rect(x + w - side, y + t, side, h - 2 * t, c); /* right */
}

static void use_texture_mode(Draw2dMode mode)
{
    if (s_mode == mode)
        return;
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetNumTexGens(1);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    s_mode = mode;
}

void draw2d_bind_texture(GXTexObj *texture)
{
    GX_LoadTexObj(texture, GX_TEXMAP0);
    use_texture_mode(MODE_TEXTURE);
}

void draw2d_bind_compact(GXTexObj *texture)
{
    GX_LoadTexObj(texture, GX_TEXMAP0);
    use_texture_mode(MODE_COMPACT);
}

bool draw2d_compact_begin(int count)
{
    if (s_mode != MODE_COMPACT || count <= 0)
        return false;
    s_draw_calls++;
    GX_Begin(GX_QUADS, COMPACT_VTXFMT, (u16)(4 * count));
    return true;
}

void draw2d_compact_quad(s16 x, s16 y, s16 w, s16 h, u8 u0, u8 v0, u8 u1, u8 v1, GXColor c)
{
    GX_Position2s16(x, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2u8(u0, v0);
    GX_Position2s16(x + w, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2u8(u1, v0);
    GX_Position2s16(x + w, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2u8(u1, v1);
    GX_Position2s16(x, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2u8(u0, v1);
}

/* Textured quads in one draw call: begin with how many, emit each, end. */
bool draw2d_textured_begin(int count)
{
    if (s_mode != MODE_TEXTURE || count <= 0)
        return false; /* nothing bound since the last untextured draw */
    s_draw_calls++;
    GX_Begin(GX_QUADS, GX_VTXFMT1, (u16)(4 * count));
    return true;
}

void draw2d_textured_quad(f32 x, f32 y, f32 w, f32 h, f32 u0, f32 v0, f32 u1, f32 v1, GXColor c)
{
    GX_Position2f32(x, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2f32(u0, v0);
    GX_Position2f32(x + w, y);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2f32(u1, v0);
    GX_Position2f32(x + w, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2f32(u1, v1);
    GX_Position2f32(x, y + h);
    GX_Color4u8(c.r, c.g, c.b, c.a);
    GX_TexCoord2f32(u0, v1);
}

void draw2d_textured_end(void)
{
    GX_End();
}

void draw2d_textured_rect(f32 x, f32 y, f32 w, f32 h, f32 u0, f32 v0, f32 u1, f32 v1, GXColor c)
{
    if (!draw2d_textured_begin(1))
        return;
    draw2d_textured_quad(x, y, w, h, u0, v0, u1, v1, c);
    draw2d_textured_end();
}
