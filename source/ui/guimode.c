#include "game/talking.h"
#include "ui/guimode.h"
#include "ui/msgbox.h"

bool guimode_window(void)
{
    return msgbox_is_open() || talking_is_open();
}
