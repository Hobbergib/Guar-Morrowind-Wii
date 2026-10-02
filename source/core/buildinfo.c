#include "build_version.h" /* generated into build/ by the Makefile */
#include "core/buildinfo.h"

const char *buildinfo_version(void)
{
    return GUAR_BUILD_VERSION;
}
