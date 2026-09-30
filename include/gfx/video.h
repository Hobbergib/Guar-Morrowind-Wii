/*
 * video.h - video output and GX setup.
 */
#ifndef GUAR_GFX_VIDEO_H
#define GUAR_GFX_VIDEO_H

#include <gccore.h>

void video_init(void);

void video_begin_frame(void);
void video_end_frame(void);

const GXRModeObj *video_mode(void);

/* True when the console is set to 16:9 in the Wii settings. Output stays
 * 640 pixels wide; the TV stretches it (anamorphic widescreen). */
bool video_is_widescreen(void);

/* The vertical copy filter (deflicker) softens text. Sharp mode disables it,
 * which usually looks best in 480p; interlaced output may flicker without it. */
void video_set_sharp_copy(bool sharp);

#endif
