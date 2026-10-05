#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
#define RATE         48000 /* ASND's own rate: it resamples without interpolating */
#define BLOCK_SIZE   1024  /* bytes: 1017 stereo frames of IMA ADPCM */
#define BLOCK_FRAMES 1017
#define RING_BLOCKS  1024 /* 1 MB: about 21 s */
#define READ_BLOCKS  16   /* one 16 KB read at a time */
#define START_BLOCKS 32   /* buffered before the music starts: about 0.7 s */
#define PCM_FRAMES   1024 /* 4 KB, 21 ms per buffer */
#define PCM_BUFFERS  3    /* playing, queued, being filled */
#define VOICE        0
#define MAX_TRACKS   64
#define MAX_FAILURES 8 /* tracks in a row that won't open: give up */

/* The reader thread runs below the main loop (LWP priority 64), so it
 * reads while the main loop waits for the GPU or the next frame. */
#define READER_PRIORITY 40
#define READER_STACK    (32 * 1024)
#define READER_IDLE_US  20000 /* nothing to do: look again after this */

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

/* The ring of IMA blocks: the reader thread writes, the audio interrupt
 * reads. Counts only grow; a block's slot is its count modulo RING_BLOCKS.
 * To drop what's buffered (music next, music off), the reader sets
 * s_flush_to to where the next track starts, then s_flush; the interrupt
 * skips there. */
static u8 *s_ring;
static volatile u32 s_written, s_read;
static volatile u32 s_flush_to;
static volatile bool s_flush;
static volatile u32 s_starved; /* buffers that ran out of music */

/* The main loop's requests to the reader. */
static volatile bool s_reading; /* music is on: keep the ring full */
static volatile bool s_skip;    /* drop the current track */
static volatile bool s_quit;
static volatile bool s_paused; /* music_pause_reads() */
static volatile bool s_busy;   /* the reader is past its pause check */

/* The reader's own; the main loop only reports them. Logging stays on the
 * main loop: the reader counts what happened and music_update() logs it. */
static FILE *s_file;
static u32 s_blocks_left;
static u32 s_random;
static volatile int s_current = -1;
static volatile int s_failures;        /* in a row */
static volatile u32 s_opened;          /* tracks opened so far */
static volatile u8 s_opened_tracks[8]; /* the last few, by s_opened % 8 */
static volatile u16 s_opened_seconds[8];
static volatile u32 s_failed; /* tracks that wouldn't open so far */
static volatile int s_last_failed;
static const char *volatile s_failure_reason;

static lwp_t s_reader = LWP_THREAD_NULL;
static u8 s_reader_stack[READER_STACK] ATTRIBUTE_ALIGN(32);

/* The main loop's own. */
static bool s_playing;
static int s_applied_volume = -1;
static u32 s_logged_opened, s_logged_failed;
static u64 s_warned_tracks; /* one warning per track is enough */
static bool s_logged_gave_up;

/* Touched only by fill_buffer(): in the audio interrupt once playing. */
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
        s_read = s_flush_to;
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
 * is free: about every 21 ms. Decoding a buffer takes well under 0.1 ms
 * and uses no floating point. */
static void voice_callback(s32 voice)
{
    ASND_AddVoice(voice, fill_buffer(), sizeof s_pcm[0]);
}

/* xorshift32: the reader's own, so the shuffle doesn't depend on whose
 * rand() state a thread gets. */
static u32 next_random(void)
{
    s_random ^= s_random << 13;
    s_random ^= s_random >> 17;
    s_random ^= s_random << 5;
    return s_random;
}

/* Where the interrupt reads next. Blocks before a pending flush point are
 * already as good as read: it will skip them. */
static u32 read_point(void)
{
    bool flush = s_flush;
    compiler_barrier();
    return flush ? s_flush_to : s_read;
}

static void close_track(void)
{
    if (s_file)
        fclose(s_file);
    s_file = NULL;
    s_blocks_left = 0;
}

/* Drops the current track and what's buffered of it. */
static void flush_track(void)
{
    close_track();
    s_flush_to = s_written;
    compiler_barrier();
    s_flush = true;
}

static void track_failed(int track, const char *why)
{
    close_track();
    s_failure_reason = why;
    s_last_failed = track;
    s_failed++;
    s_failures++;
}

/* Opens a random track, not the one just played. */
static void open_next_track(void)
{
    int next = (int)(next_random() % (u32)s_track_count);
    if (s_track_count > 1 && next == s_current)
        next = (int)((u32)next + 1 + next_random() % (u32)(s_track_count - 1)) % s_track_count;
    s_current = next;

    char relative[256], path[256];
    snprintf(relative, sizeof relative, "data/%s", s_tracks[next]);
    GmuHeader h;
    if (!storage_path(path, sizeof path, relative) || !(s_file = fopen(path, "rb")) ||
        fread(&h, sizeof h, 1, s_file) != 1 || memcmp(h.magic, "GMUS", 4) != 0 || h.version != 1 ||
        h.channels != CHANNELS || h.block_size != BLOCK_SIZE || h.block_frames != BLOCK_FRAMES) {
        track_failed(next, "missing or not a usable .gmu file");
        return;
    }
    if (h.rate != RATE) {
        track_failed(next, "made for another sample rate: convert the music again");
        return;
    }
    s_failures = 0;
    s_blocks_left = h.block_count;
    s_opened_tracks[s_opened % 8] = (u8)next;
    s_opened_seconds[s_opened % 8] = (u16)(h.frames / RATE);
    compiler_barrier();
    s_opened++;
}

/* One read of up to READ_BLOCKS into the ring, if there's room. False
 * when there was nothing to do. */
static bool read_ahead(void)
{
    if (!s_file && s_failures < MAX_FAILURES)
        open_next_track();
    if (!s_file)
        return false;
    u32 slot = s_written % RING_BLOCKS;
    u32 room = RING_BLOCKS - (s_written - read_point());
    u32 n = READ_BLOCKS;
    if (n > room)
        return false;
    if (n > s_blocks_left)
        n = s_blocks_left;
    if (n > RING_BLOCKS - slot)
        n = RING_BLOCKS - slot;
    size_t got = n ? fread(s_ring + slot * BLOCK_SIZE, BLOCK_SIZE, n, s_file) : 0;
    compiler_barrier(); /* the blocks are in memory before the count says so */
    s_written += (u32)got;
    s_blocks_left -= (u32)got;
    if (got < n || s_blocks_left == 0)
        close_track(); /* the next read opens the next track: no gap */
    return true;
}

static void *reader_main(void *arg)
{
    (void)arg;
    while (!s_quit) {
        s_busy = true; /* before looking at s_paused: see music_pause_reads() */
        if (s_paused) {
            s_busy = false;
            usleep(READER_IDLE_US);
            continue;
        }
        if (s_skip) {
            s_skip = false;
            flush_track();
        }
        if (!s_reading) {
            if (s_file)
                flush_track(); /* music off: start afresh when it's back */
            s_busy = false;
            usleep(READER_IDLE_US);
            continue;
        }
        bool did_read = read_ahead();
        s_busy = false;
        if (!did_read)
            usleep(READER_IDLE_US);
    }
    s_busy = false;
    close_track();
    return NULL;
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
    s_random = (u32)gettime() | 1;
    ASND_Init();
    ASND_Pause(0);
    if (LWP_CreateThread(&s_reader, reader_main, NULL, s_reader_stack, sizeof s_reader_stack,
                         READER_PRIORITY) != 0) {
        log_error("music", "couldn't start the reader thread");
        s_reader = LWP_THREAD_NULL;
        s_ring = NULL;
        return;
    }
    log_info("music", "%d exploration tracks", s_track_count);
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
    s_reading = false;
}

/* What the reader did since the last frame, in the log. */
static void log_reader(void)
{
    if (s_failed != s_logged_failed) {
        int track = s_last_failed;
        if (!(s_warned_tracks & (1ull << track)))
            log_warn("music", "%s: %s", s_tracks[track], s_failure_reason);
        s_warned_tracks |= 1ull << track;
        s_logged_failed = s_failed;
    }
    u32 opened = s_opened;
    if (opened - s_logged_opened > 8)
        s_logged_opened = opened - 8;
    for (; s_logged_opened != opened; s_logged_opened++)
        log_info("music", "next up: %s (%u s)", s_tracks[s_opened_tracks[s_logged_opened % 8]],
                 (unsigned)s_opened_seconds[s_logged_opened % 8]);
    if (s_failures >= MAX_FAILURES && !s_logged_gave_up) {
        log_warn("music", "%d tracks in a row didn't open: no more music", MAX_FAILURES);
        s_logged_gave_up = true;
    }
}

void music_update(void)
{
    if (!s_ring)
        return;
    log_reader();
    if (!s_enabled) {
        stop();
        return;
    }
    s_reading = true;
    if (!s_playing) {
        /* Start the voice once a little is buffered (or no more is coming). */
        u32 buffered = s_written - read_point();
        if (buffered < START_BLOCKS && !(buffered > 0 && s_failures >= MAX_FAILURES))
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
}

void music_pause_reads(bool paused)
{
    s_paused = paused;
    /* Wait for a read under way (at most 16 KB): the reader sets s_busy
     * before it looks at s_paused, so once it's clear it won't read. */
    while (paused && s_busy)
        usleep(1000);
}

void music_shutdown(void)
{
    if (!s_ring)
        return;
    stop();
    s_quit = true;
    LWP_JoinThread(s_reader, NULL);
    ASND_End();
}

static void cmd_music(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "next") == 0) {
        if (!s_playing) {
            console_print("no music playing");
            return;
        }
        s_skip = true; /* the reader drops the track and what's buffered */
        console_print("skipping to another track");
        return;
    }
    if (s_track_count == 0) {
        console_print("no music: convert it with guarconv music build and copy it to guar/data");
        return;
    }
    int current = s_current;
    console_printf("%s: %s, volume %d%%; %u s buffered; ran out %u times",
                   s_playing ? "playing" : "stopped", current >= 0 ? s_tracks[current] : "-",
                   s_volume, (unsigned)((s_written - read_point()) * BLOCK_FRAMES / RATE),
                   (unsigned)s_starved);
}
