#include <ogc/system.h>

#include "core/log.h"
#include "core/mem2.h"

void *mem2_take(u32 size, const char *what)
{
    u32 free_before = SYS_GetArena2Size();
    u8 *lo = (u8 *)(((u32)SYS_GetArena2Lo() + 31) & ~31u);
    if (lo + size > (u8 *)SYS_GetArena2Hi()) {
        log_error("mem2", "no room for %s (%u KB; %u KB free)", what, (unsigned)(size / 1024),
                  (unsigned)(free_before / 1024));
        return NULL;
    }
    SYS_SetArena2Lo(lo + size);
    log_info("mem2", "%s: %u KB (%u KB was free)", what, (unsigned)(size / 1024),
             (unsigned)(free_before / 1024));
    return lo;
}
