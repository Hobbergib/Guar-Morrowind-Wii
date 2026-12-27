#include "game/talking.h"
#include "ui/guimode.h"
#include "ui/journalview.h"
#include "ui/msgbox.h"

bool guimode_window(void)
{
    return msgbox_is_open() || guimode_covered();
}

bool guimode_covered(void)
{
    return talking_is_open() || journalview_is_open();
}
