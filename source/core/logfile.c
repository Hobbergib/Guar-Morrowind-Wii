#include <gccore.h>
#include <ogc/lwp.h>
#include <ogc/mutex.h>
#include <ogc/semaphore.h>
#include <string.h>

#include "core/log.h"
#include "core/logfile.h"
#include "core/storage.h"

#define LOG_FILE  "logs/guar.log"
#define PREV_FILE "logs/guar.prev.log"

/* The writer's thread: above the loaders (30, 32), which can build a cell's
 * land for tens of milliseconds, so a write isn't left half done behind
 * one; below the music's reader (40) and the main loop (64). It hardly
 * uses the CPU: nearly all of a write is waiting for the drive. */
#define WRITER_PRIORITY 35

static lwp_t s_writer = LWP_THREAD_NULL;
static u8 s_writer_stack[16 * 1024] ATTRIBUTE_ALIGN(8);
static sem_t s_wake = LWP_SEM_NULL;
static mutex_t s_file_lock = LWP_MUTEX_NULL; /* held while writing */
static char s_handed[LOG_BUFFER_SIZE];       /* text for the writer */
static size_t s_handed_len;                  /* 0: written, room for more */
static volatile bool s_quit;

/* With s_file_lock held: what was handed over, if it isn't written yet. */
static void write_handed(void)
{
    size_t len = __atomic_load_n(&s_handed_len, __ATOMIC_ACQUIRE);
    if (!len)
        return;
    storage_append(LOG_FILE, s_handed, len); /* on failure dropped, as log.c does */
    __atomic_store_n(&s_handed_len, 0, __ATOMIC_RELEASE);
}

static void *writer_main(void *arg)
{
    (void)arg;
    while (!s_quit) {
        LWP_SemWait(s_wake);
        LWP_MutexLock(s_file_lock);
        write_handed();
        LWP_MutexUnlock(s_file_lock);
    }
    return NULL;
}

/* log.h's LogBackground (main loop). */
static bool hand_over(const char *text, size_t len)
{
    if (len > sizeof s_handed || __atomic_load_n(&s_handed_len, __ATOMIC_ACQUIRE))
        return false;
    memcpy(s_handed, text, len);
    __atomic_store_n(&s_handed_len, len, __ATOMIC_RELEASE);
    LWP_SemPost(s_wake);
    return true;
}

/* log.h's LogWriter: there and then, after what was handed over. */
static bool write_log(const char *text, size_t len)
{
    if (s_writer == LWP_THREAD_NULL)
        return storage_append(LOG_FILE, text, len);
    LWP_MutexLock(s_file_lock);
    write_handed();
    bool ok = storage_append(LOG_FILE, text, len);
    LWP_MutexUnlock(s_file_lock);
    return ok;
}

static void start_writer(void)
{
    if (LWP_MutexInit(&s_file_lock, false) != 0 || LWP_SemInit(&s_wake, 0, 1) != 0 ||
        LWP_CreateThread(&s_writer, writer_main, NULL, s_writer_stack, sizeof s_writer_stack,
                         WRITER_PRIORITY) != 0) {
        s_writer = LWP_THREAD_NULL;
        log_warn("log", "no writer thread: the main loop writes the log");
        return;
    }
    log_set_background(hand_over);
}

void logfile_shutdown(void)
{
    if (s_writer == LWP_THREAD_NULL)
        return;
    log_set_background(NULL);
    s_quit = true;
    LWP_SemPost(s_wake);
    LWP_JoinThread(s_writer, NULL); /* finishes what it was handed */
    s_writer = LWP_THREAD_NULL;
}

void logfile_start(void)
{
    if (!storage_device())
        return;
    if (!storage_make_folder("logs")) {
        log_warn("log", "couldn't create the logs folder");
        return;
    }
    storage_replace(LOG_FILE, PREV_FILE); /* fails harmlessly on the first run */
    log_set_writer(write_log);
    start_writer();
    log_info("log", "writing logs/guar.log");
}

static lwp_t s_main_thread;
static mutex_t s_queue_lock;

static bool on_main_thread(void)
{
    return LWP_GetSelf() == s_main_thread;
}

static void lock_queue(void)
{
    LWP_MutexLock(s_queue_lock);
}

static void unlock_queue(void)
{
    LWP_MutexUnlock(s_queue_lock);
}

void logfile_init_threads(void)
{
    if (LWP_MutexInit(&s_queue_lock, false) != 0) {
        log_error("log", "no mutex for other threads' lines");
        return;
    }
    s_main_thread = LWP_GetSelf();
    LogThreads threads = { on_main_thread, lock_queue, unlock_queue };
    log_set_threads(&threads);
}
