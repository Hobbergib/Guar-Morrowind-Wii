#include <gccore.h>

#include "gfx/draw2d.h"
#include "gfx/video.h"

static f32 s_extra_x;

void draw2d_begin(void)
{
    /* In 16:9 the same 480 lines span a wider area, so widen the canvas. */
    s_extra_x = video_is_widescreen() ? (UI_HEIGHT * 16.0f / 9.0f - UI_WIDTH) * 0.5f : 0.0f;

    Mtx44 proj;
    guOrtho(proj, 0.0f, UI_HEIGHT, -s_extra_x, UI_WIDTH + s_extra_x, 0.0f, 1.0f);
    GX_LoadProjectionMtx(proj, GX_ORTHOGRAPHIC);

    Mtx model;
    guMtxIdentity(model);
    GX_LoadPosMtxImm(model, GX_PNMTX0);
    GX_SetCurrentMtx(GX_PNMTX0);

    /* Vertex format 0: 2D float position + RGBA8 color. */
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

    /* One TEV stage that passes vertex color straight through. */
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE,
                   GX_AF_NONE);
    GX_SetNumTexGens(0);
    GX_SetNumTevStages(1);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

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

void draw2d_rect(f32 x, f32 y, f32 w, f32 h, GXColor c)
{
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

void draw2d_rect_outline(f32 x, f32 y, f32 w, f32 h, f32 t, GXColor c)
{
    draw2d_rect(x, y, w, t, c);                     /* top */
    draw2d_rect(x, y + h - t, w, t, c);             /* bottom */
    draw2d_rect(x, y + t, t, h - 2 * t, c);         /* left */
    draw2d_rect(x + w - t, y + t, t, h - 2 * t, c); /* right */
}
