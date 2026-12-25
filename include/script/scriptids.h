/*
 * scriptids.h - every ID a script can name (pack/scriptids.bin, docs/
 * formats.md), and the script each has: what OpenMW's CompilerContext and
 * ESMStore know, for the console's compiler (script/consolescript.h) and for
 * other scripts' variables (script/scriptmembers.h).
 *
 * Memory: the file (12 bytes an ID, and the scripts' names; 194 KB for the
 * game's 15,080), in MEM2.
 */
#ifndef GUAR_SCRIPT_SCRIPTIDS_H
#define GUAR_SCRIPT_SCRIPTIDS_H

#include <stdbool.h>

/* During start-up, with the other MEM2 blocks. */
void scriptids_init(void);

bool scriptids_has(const char *id);

/* The script an ID names: itself if it's a script (*is_script), else its
 * object's. NULL: it has none, or there's no such ID. */
const char *scriptids_script(const char *id, bool *is_script);

#endif
