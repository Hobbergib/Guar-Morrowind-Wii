#include <ogc/lwp.h>
#include <ogc/mutex.h>

#include "core/log.h"
#include "core/logfile.h"
#include "core/storage.h"

#define LOG_FILE  "logs/guar.log"
#define PREV_FILE "logs/guar.prev.log"

static bool write_log(const char *text, size_t len)
{
    return storage_append(LOG_FILE, text, len);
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
