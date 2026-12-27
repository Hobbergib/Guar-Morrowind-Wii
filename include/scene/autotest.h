/*
 * autotest.h - scripted test runs: when the data folder holds autotest.txt
 * (guar/autotest.txt on the SD card or USB drive), it's run line by line,
 * standing in for the controller, and each "expect" line logs whether it
 * held. Made for Dolphin (tools/autotest.py runs one there and reads the
 * log), so changes can be checked without the Wii; the same file works on
 * the Wii. Delete the file to play normally.
 *
 * One command a line ("#" starts a comment):
 *   run <console command>        e.g. run coe -2 -9
 *   wait <frames>                let frames pass
 *   wait loaded                  until the cell has loaded and the player stands
 *   wait arrived                 until the loading screen goes, as the player
 *                                arrives (other cells may still be loading)
 *   wait perf                    until the perf command has finished (its
 *                                results are in the log)
 *   wait at ...                  until an object is somewhere, so high, or plays
 *   wait height ...              an animation: as "expect at", "expect height"
 *   wait playing ...             and "expect playing" say it, 90 seconds at most
 *   view <yaw> <pitch>           look this way (degrees; yaw 0 is north, clockwise)
 *   stick <forward> <side> <frames>  hold the stick (-1 to 1) for frames
 *   stick <forward> <side>       leave the stick there while the next lines
 *                                run (stick 0 0 lets go)
 *   device <name>                show prompts for gamecube, wiimote, nunchuk or
 *                                classic (none: the one last used)
 *   press <action>               press an action's button for one frame:
 *                                activate, jump, menu, back, up, down, left,
 *                                right, tabprev, tabnext (input_action_name)
 *   hold <action>                keep an action's button down while the next
 *                                lines run (hold none lets go): hold activate
 *                                with tcl flies fast
 *   pad <controller> press <button>    work one of Dolphin's controllers, and
 *   pad <controller> release <button>  wait until the game sees it change (tap:
 *   pad <controller> tap <button>      press, then release): tools/autotest.py
 *   pad <controller> stick <x> <y>     does it (its PADS has the names; "pad
 *                                plug press nunchuk" plugs one in). From the
 *                                first pad line on, the real controllers count
 *                                whenever the script isn't pressing or pushing
 *                                anything itself
 *   pad wiimote point <x> <y>    point the Wii Remote (-1 to 1 each way from
 *                                the middle); it takes some frames to get there
 *   ask <text>                   in a talk: give the answer with that text in it,
 *                                or ask about the topic called that (it fails if
 *                                there's neither)
 *   expect standing              the player is on the ground
 *   expect airborne              the player is in the air (jumping, falling)
 *   expect cell <text>           the cell's name contains text
 *   expect cells <n>             n cells are in (the 3x3 outside, or the interior)
 *   expect facing <text>         the door faced is named, or leads to, text; or
 *                                whoever is faced is called so
 *   expect facing nothing        neither a door nor anybody is faced
 *   expect message <text>        the message on screen contains text
 *   expect reads <n>             the main loop has read the pack n times since
 *                                the last "log" line (or "expect reads")
 *   expect near <x> <y> <z> <within>  the feet are that close to there
 *   expect in <x0> <y0> <z0> <x1> <y1> <z1>  the feet are in that box
 *   expect eye <x> <y> <z> <within>  the eye is that far from the feet
 *                                (east, north, up)
 *   expect changes <n>           the world state holds n changed objects
 *   expect loadscreen <text>     the last loading screen showed text: "splash
 *                                <pack name>", "frame" or "black"
 *                                (ui/loadscreen.h)
 *   expect font <size>           the game's font is loaded, lines size tall
 *   expect textwidth <n> <text>  text is n pixels wide in the game's font
 *   expect menu <text>           what the menu has focused contains text
 *                                ("Main menu: Options", "Options, Audio: Music")
 *   expect menu closed           no menu is open
 *   expect setting <key> <value> a setting's value, as "get" shows it
 *   expect global <name> <value> [within]
 *                                a global variable's value (within: how far
 *                                off it may be)
 *   expect global <name> above <value>
 *   expect disabled <id>         an object in the active cells is disabled
 *   expect enabled <id>          ...or isn't
 *   expect triangles <n>         the shown placed objects' triangles in the 3x3
 *   expect gone <id>             no object with that ID in the active cells
 *   expect drawn <x> <y> <z> <within> <id>
 *                                how much an object's matrix scales its model
 *                                along the model's axes (an NPC: its scale by
 *                                its race's weight, weight, height)
 *   expect at <x> <y> <z> <within> <id>
 *                                an object is that close to there now
 *   expect height <low> <high> <id>
 *                                an object is between those heights now
 *   expect playing <group> <id>  a creature or NPC plays that animation
 *                                ("walkforward")
 *   expect console <text>        one of the console's last 8 lines has text
 *                                (this script's own lines there don't count)
 *   expect said <n> <text>       n of the console's kept lines have text
 *   expect scrolled <n>          the console scrolled back at least n lines (0: not)
 *   expect input <text>          the console's command line is text
 *   expect pad <label>           the console's on-screen keyboard is on that key
 *   expect pad closed            ...isn't open
 *   expect held <action>         an action's button is down (hold's names;
 *                                "expect held nothing": none is)
 *   expect button <action> <name>  prompts call that action's button this, on
 *                                the controller last used (no name: it has none)
 *   expect msgbox <label>        a message box with buttons is open, on that button
 *   expect msgbox closed         ...isn't open
 *   expect missing <function> <n>  a function Guar doesn't have stopped n
 *                                scripts, or was passed over
 *   expect talk <text>           what a talk's window has picked contains text
 *                                ("Fargoth: latest rumors", "Fargoth asks: Yes",
 *                                "Fargoth says goodbye")
 *   expect talk closed           nobody's talking
 *   expect told <text>           one of the last four things said in it, or its
 *                                title, contains text
 *   expect topic <name>          the topic can be asked about
 *   expect notopic <name>        ...or can't
 *   expect journal <quest> <index>  how far the player is in a quest
 *   expect book <text>           what the journal's window is at contains text
 *                                (ui/journalview.h's journalview_focus_text)
 *   expect book closed           ...or it's closed
 *   expect book drawn            all of its pictures are there
 *   expect page <text>           text is on the two pages it's open at
 *   expect nopage <text>         ...or isn't
 *   shot <label>                 a screenshot (gfx/screenshot.h), labeled; waits
 *                                until it's saved
 *   log <text>                   a line in the log, to find a place in it
 *   print <n>                    the console's last n lines in the log ("run
 *                                clear" first for just what follows)
 *   exit                         end the run (it ends after the last line too)
 * The log gets "autotest: ok ..." or "autotest: FAILED ...", and at the end
 * "autotest: done: N passed, M failed".
 *
 * Memory: the script, at most 8 KB, .bss.
 */
#ifndef GUAR_SCENE_AUTOTEST_H
#define GUAR_SCENE_AUTOTEST_H

#include <stdbool.h>

/* Reads autotest.txt, if there is one. Call after the settings load. */
void autotest_init(void);

/* Runs the script on: once a frame, right after input_update(). */
void autotest_frame(void);

/* Whether the run has ended (the main loop then exits). */
bool autotest_finished(void);

#endif
