#include "core/log.h"
#include "core/settings.h"
#include "core/settingsfile.h"
#include "core/storage.h"

#define FILE_NAME "settings.cfg"
#define FILE_MAX  8192 /* plenty for "key = value" lines; static, not on the heap */

static char s_text[FILE_MAX];

static void warn(int line, const char *message)
{
    log_warn("settings", FILE_NAME " line %d: %s", line, message);
}

static void save_after_change(void)
{
    settingsfile_save();
}

void settingsfile_load(void)
{
    if (storage_read_text(FILE_NAME, s_text, sizeof s_text)) {
        int applied = settings_read_text(s_text, warn);
        log_info("settings", "loaded %d setting%s from " FILE_NAME, applied,
                 applied == 1 ? "" : "s");
    } else {
        log_info("settings", "no " FILE_NAME " yet: using defaults");
    }
    settings_set_change_hook(save_after_change);
}

bool settingsfile_save(void)
{
    if (!storage_device())
        return false;
    size_t len = settings_write_text(s_text, sizeof s_text);
    if (len == 0 || !storage_write_safely(FILE_NAME, s_text, len)) {
        log_warn("settings", "couldn't save " FILE_NAME);
        return false;
    }
    log_debug("settings", "saved " FILE_NAME);
    return true;
}
