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
