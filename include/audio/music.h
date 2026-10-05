/*
 * music.h - the game's exploration music, shuffled (guarconv music build).
 *
 * Tracks are .gmu files (IMA ADPCM, 48 kHz stereo; docs/formats.md) in
 * guar/data/music, listed in music/music.txt. A reader thread, below the
 * main loop's priority, keeps a ring buffer full, 16 KB at a time, while
 * the main loop waits for the GPU; ASND's voice callback, in the audio
 * interrupt, decodes the next buffer from it (audio/ima.c). So reading
 * never lands in a frame, and music keeps playing while the main loop is
 * busy, such as loading a cell. Tracks follow each other without a gap,
 * shuffled, never the same twice in a row.
 *
 * Settings: music.enabled, music.volume (0-100). Console: music (what's
 * playing), music next.
 *
 * Memory: the ring buffer (1 MB, about 21 s) from MEM2 at start-up; three
 * 4 KB PCM buffers and the reader's 32 KB stack in .bss; the track list on
 * the heap (a few KB).
 */
#ifndef GUAR_AUDIO_MUSIC_H
#define GUAR_AUDIO_MUSIC_H

#include <stdbool.h>

/* Starts the sound library and reads the track list. Call after
 * storage_init() and before settingsfile_load(). */
void music_init(void);

/* Keeps the buffer full and starts the next track; once a frame. */
void music_update(void);

/* Stops (and restarts) the reader's file reads, for measuring the drive
 * (core/diskbench.c); what's buffered keeps playing. */
void music_pause_reads(bool paused);

void music_shutdown(void);

#endif
