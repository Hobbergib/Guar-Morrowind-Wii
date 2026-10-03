/*
 * music.h - the game's exploration music, shuffled (guarconv music build).
 *
 * Tracks are .gmu files (IMA ADPCM, 32 kHz stereo; docs/formats.md) in
 * guar/data/music, listed in music/music.txt. The main loop reads ahead
 * into a ring buffer, a few 16 KB reads a second; ASND's voice callback,
 * from the audio interrupt, decodes the next buffer from it (audio/ima.c).
 * So music keeps playing while the main loop is busy, such as loading a
 * cell, for as long as the buffer lasts (about 30 s). Tracks follow each
 * other without a gap, shuffled, never the same twice in a row.
 *
 * Settings: music.enabled, music.volume (0-100). Console: music (what's
 * playing), music next.
 *
 * Memory: the ring buffer (1 MB) from MEM2 at start-up; three 4 KB PCM
 * buffers in .bss; the track list on the heap (a few KB).
 */
#ifndef GUAR_AUDIO_MUSIC_H
#define GUAR_AUDIO_MUSIC_H

/* Starts the sound library and reads the track list. Call after
 * storage_init() and before settingsfile_load(). */
void music_init(void);

/* Keeps the buffer full and starts the next track; once a frame. */
void music_update(void);

void music_shutdown(void);

#endif
