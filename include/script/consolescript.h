/*
 * consolescript.h - the console's MWScript, as OpenMW's console: a line no
 * console command takes (and "set ... to ..."), compiled by OpenMW's
 * compiler on the Wii (script/consolecompile.h) and run at once by the
 * interpreter, on the selected object (the last one "pick" picked: its
 * script's variables, and the object functions work on, as OpenMW's
 * console works on the one clicked). An expression prints its value
 * ("GameHour"); errors print as OpenMW's console prints them. Every line
 * and its output go to the log too.
 *
 *   player->GetPos x          "chest_01"->Disable          set GameHour to 12
 *   StartScript MyScript      GetDisabled (the selected one's)
 *
 * The compiler knows the game's IDs from the pack (pack/scriptids.bin,
 * docs/formats.md), as OpenMW's CompilerContext knows them.
 *
 * Memory: the IDs (12 bytes each) in MEM2, and the console arena
 * (script/consolearena.h: CONSOLEARENA_SIZE of MEM2), both taken at
 * start-up.
 */
#ifndef GUAR_SCRIPT_CONSOLESCRIPT_H
#define GUAR_SCRIPT_CONSOLESCRIPT_H

/* Call during start-up, with the other MEM2 blocks, after the scripts
 * (scriptstore_init) and the globals. */
void consolescript_init(void);

/* Compiles and runs a line (the console's fallback). */
void consolescript_run(const char *line);

#endif
