#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <asndlib.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "audio/ima.h"
#include "audio/music.h"
#include "core/console.h"
#include "core/log.h"
#include "core/mem2.h"
#include "core/settings.h"
#include "core/storage.h"

#define LIST_NAME    "data/music/music.txt"
#define CHANNELS     2
#define RATE         32000
#define BLOCK_SIZE   1024 /* bytes: 1017 stereo frames of IMA ADPCM */
#define BLOCK_FRAMES 1017
#define RING_BLOCKS  1024 /* 1 MB: about 32 s */
#define READ_BLOCKS  16   /* one 16 KB read at a time */
#define START_BLOCKS 64   /* buffered before the music starts */
#define PCM_FRAMES   1024 /* 4 KB, 32 ms per buffer */
#define PCM_BUFFERS  3    /* playing, queued, being filled */
#define VOICE        0
#define MAX_TRACKS   64
#define MAX_FAILURES 8 /* tracks in a row that won't open: give up */

/* A .gmu file's header (docs/formats.md), big-endian like the Wii. */
typedef struct GmuHeader {
    char magic[4];
    u16 version;
    u16 channels;
    u32 rate;
    u32 block_size;
    u32 block_frames;
    u32 block_count;
    u32 frames;
    u8 reserved[4];
} GmuHeader;

_Static_assert(sizeof(GmuHeader) == 32, "the .gmu header is 32 bytes");

static bool s_enabled = true;
static int s_volume = 60; /* percent */

static char *s_list;
static const char *s_tracks[MAX_TRACKS]; /* explore tracks, paths under data/ */
static int s_track_count;
static int s_current = -1;
static int s_failures;

/* The ring of IMA blocks: the main loop writes, the audio interrupt reads.
 * Counts only grow; a block's slot is its count modulo RING_BLOCKS. */
static u8 *s_ring;
static volatile u32 s_written, s_read;
static volatile bool s_flush;  /* drop what's buffered (music next) */
static volatile u32 s_starved; /* buffers that ran out of music */

static FILE *s_file;
static u32 s_blocks_left;
static bool s_playing;
static int s_applied_volume = -1;

/* Touched only by fill_buffer(), in the audio interrupt once playing. */
static s16 s_pcm[PCM_BUFFERS][PCM_FRAMES * CHANNELS] ATTRIBUTE_ALIGN(32);
static int s_pcm_next;
static s16 s_decoded[BLOCK_FRAMES * CHANNELS];
static int s_decoded_pos, s_decoded_len;

static void cmd_music(int argc, char **argv);

static void compiler_barrier(void)
{
    __asm__ volatile("" ::: "memory");
}

/* The next PCM buffer, decoded from the ring (silence if it's empty). */
static s16 *fill_buffer(void)
{
    s16 *out = s_pcm[s_pcm_next];
    s_pcm_next = (s_pcm_next + 1) % PCM_BUFFERS;
    if (s_flush) {
        s_read = s_written;
        s_decoded_pos = s_decoded_len = 0;
        s_flush = false;
    }
    int filled = 0;
    while (filled < PCM_FRAMES) {
        if (s_decoded_pos >= s_decoded_len) {
            if (s_read == s_written) {
                memset(out + filled * CHANNELS, 0, (size_t)(PCM_FRAMES - filled) * CHANNELS * 2);
                s_starved++;
                break;
            }
            ima_decode_block(s_ring + (s_read % RING_BLOCKS) * BLOCK_SIZE, BLOCK_SIZE, CHANNELS,
                             s_decoded);
            s_read++;
            s_decoded_pos = 0;
            s_decoded_len = BLOCK_FRAMES;
        }
        int n = s_decoded_len - s_decoded_pos;
        if (n > PCM_FRAMES - filled)
            n = PCM_FRAMES - filled;
        memcpy(out + filled * CHANNELS, s_decoded + s_decoded_pos * CHANNELS,
               (size_t)n * CHANNELS * 2);
        filled += n;
        s_decoded_pos += n;
    }
    DCFlushRange(out, sizeof s_pcm[0]); /* the DSP reads it from memory */
    return out;
}

/* ASND calls this from the audio interrupt when the voice's second buffer
 * is free: about every 32 ms. Decoding a buffer takes well under 0.1 ms. */
static void voice_callback(s32 voice)
{
    ASND_AddVoice(voice, fill_buffer(), sizeof s_pcm[0]);
}

void music_init(void)
{
    settings_add_bool("music.enabled", &s_enabled, "play the exploration music");
    settings_add_int("music.volume", &s_volume, 0, 100, "music volume, percent");
    console_add_command("music", "music [next]      what's playing, or skip to another track",
                        cmd_music);

    char path[256];
    FILE *f = NULL;
    long size = 0;
    if (storage_path(path, sizeof path, LIST_NAME) && (f = fopen(path, "rb"))) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (!f || size <= 0 || !(s_list = malloc((size_t)size + 1)) ||
        fread(s_list, 1, (size_t)size, f) != (size_t)size) {
        if (f)
            fclose(f);
        log_info("music", "no music: convert it with guarconv music build");
        return;
    }
    fclose(f);
    s_list[size] = '\0';
    /* "kind <tab> path <tab> seconds" per line; for now only explore. */
    for (char *line = strtok(s_list, "\r\n"); line && s_track_count < MAX_TRACKS;
         line = strtok(NULL, "\r\n")) {
        char *tab1 = strchr(line, '\t');
        if (!tab1)
            continue;
        char *tab2 = strchr(tab1 + 1, '\t');
        if (tab2)
            *tab2 = '\0';
        if (strncmp(line, "explore\t", 8) == 0)
            s_tracks[s_track_count++] = tab1 + 1;
    }
    if (s_track_count == 0) {
        log_info("music", "no exploration tracks in %s", LIST_NAME);
        return;
    }
    s_ring = mem2_take(RING_BLOCKS * BLOCK_SIZE, "music buffer");
    if (!s_ring)
        return;
    srand((unsigned)gettime());
    ASND_Init();
    ASND_Pause(0);
    log_info("music", "%d exploration tracks", s_track_count);
}

static void close_track(void)
{
    if (s_file)
        fclose(s_file);
    s_file = NULL;
    s_blocks_left = 0;
}

/* Opens a random track, not the one just played. */
static void open_next_track(void)
{
    int next = rand() % s_track_count;
    if (s_track_count > 1 && next == s_current)
        next = (next + 1 + rand() % (s_track_count - 1)) % s_track_count;
    s_current = next;

    char relative[256], path[256];
    snprintf(relative, sizeof relative, "data/%s", s_tracks[next]);
    GmuHeader h;
    if (!storage_path(path, sizeof path, relative) || !(s_file = fopen(path, "rb")) ||
        fread(&h, sizeof h, 1, s_file) != 1 || memcmp(h.magic, "GMUS", 4) != 0 || h.version != 1 ||
        h.channels != CHANNELS || h.rate != RATE || h.block_size != BLOCK_SIZE ||
        h.block_frames != BLOCK_FRAMES) {
        log_warn("music", "%s: missing or not a usable .gmu file", s_tracks[next]);
        close_track();
        s_failures++;
        return;
    }
    s_failures = 0;
    s_blocks_left = h.block_count;
    log_info("music", "next up: %s (%u s)", s_tracks[next], (unsigned)(h.frames / RATE));
}

/* One read of up to READ_BLOCKS into the ring, if there's room. */
static void read_ahead(void)
{
    if (!s_file && s_failures < MAX_FAILURES)
        open_next_track();
    if (!s_file)
        return;
    u32 slot = s_written % RING_BLOCKS;
    u32 room = RING_BLOCKS - (s_written - s_read);
    u32 n = READ_BLOCKS;
    if (n > room)
        return;
    if (n > s_blocks_left)
        n = s_blocks_left;
    if (n > RING_BLOCKS - slot)
        n = RING_BLOCKS - slot;
    size_t got = n ? fread(s_ring + slot * BLOCK_SIZE, BLOCK_SIZE, n, s_file) : 0;
    compiler_barrier(); /* the blocks are in memory before the count says so */
    s_written += (u32)got;
    s_blocks_left -= (u32)got;
    if (got < n || s_blocks_left == 0)
        close_track(); /* the next update opens the next track: no gap */
}

static int asnd_volume(void)
{
    return s_volume * 255 / 100;
}

static void stop(void)
{
    if (s_playing)
        ASND_StopVoice(VOICE);
    s_playing = false;
    close_track();
    s_read = s_written;
    s_decoded_pos = s_decoded_len = 0;
}

void music_update(void)
{
    if (!s_ring)
        return;
    if (!s_enabled) {
        stop();
        return;
    }
    if (!s_playing) {
        /* Buffer a couple of seconds first, then start the voice. */
        while (s_written - s_read < START_BLOCKS && s_failures < MAX_FAILURES) {
            u32 before = s_written;
            read_ahead();
            if (s_written == before && !s_file && s_failures >= MAX_FAILURES)
                break;
        }
        if (s_written == s_read)
            return;
        int volume = asnd_volume();
        ASND_SetVoice(VOICE, VOICE_STEREO_16BIT, RATE, 0, fill_buffer(), sizeof s_pcm[0], volume,
                      volume, voice_callback);
        s_applied_volume = s_volume;
        s_playing = true;
        return;
    }
    if (s_applied_volume != s_volume) {
        ASND_ChangeVolumeVoice(VOICE, asnd_volume(), asnd_volume());
        s_applied_volume = s_volume;
    }
    read_ahead();
}

void music_shutdown(void)
{
    if (!s_ring)
        return;
    stop();
    ASND_End();
}

static void cmd_music(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "next") == 0) {
        if (!s_playing) {
            console_print("no music playing");
            return;
        }
        close_track();
        s_flush = true; /* the audio interrupt drops what's buffered */
        console_print("skipping to another track");
        return;
    }
    if (s_track_count == 0) {
        console_print("no music: convert it with guarconv music build and copy it to guar/data");
        return;
    }
    console_printf("%s: %s, volume %d%%; %u s buffered; ran out %u times",
                   s_playing ? "playing" : "stopped", s_current >= 0 ? s_tracks[s_current] : "-",
                   s_volume, (unsigned)((s_written - s_read) * BLOCK_FRAMES / RATE),
                   (unsigned)s_starved);
}
