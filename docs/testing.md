# Testing a new build

Use this every time there's a new build to try. The first-time setup (installing tools and cloning) is under **Setup** in [development.md](development.md).

## Checklist

1. **Open a terminal and go to the project:**

   ```sh
   cd ~/Guar-Morrowind-Wii
   ```

2. **Get the latest code for the branch being tested.** The branch name is at the top of the pull request page ("wants to merge … from `claude/…`"). While a pull request is open, that's where new work lives. After it's merged, use `main`.

   ```sh
   git fetch
   git switch claude/keen-hopper-91o7ot   # the branch name from the pull request
   git pull
   ```

   If `git pull` says your local changes would be overwritten, run `git status` to see which files. If you didn't mean to change them, `git restore .` puts them back, and then `git pull` again.

3. **Check your tools:**

   ```sh
   make doctor
   ```

   Every line should say `[ ok ]`, apart from the optional Dolphin/WIILOAD notes.

4. **Build from scratch and start Dolphin:**

   ```sh
   make clean && make dolphin
   ```

5. **Test what's new.** Each pull request, or my message about it, lists what to try.

6. **Always check these too:**
   - [ ] It starts in Seyda Neen (without game data, in the input test), with no error from Dolphin. Start or + opens the main menu.
   - [ ] **Input test** in the main menu: the ports of your GameCube controllers are after `GameCube ports`. A dash means none is seen; in Dolphin that usually means it thinks the controller is unplugged (see Troubleshooting in [development.md](development.md)).
   - [ ] Holding a button there frames what it does, and the kind of controller you're using is framed along the top.
   - [ ] Sticks move the squares under `Move` and `Look`; the Wii Remote changes `Pointer`.
   - [ ] Back in the game, the debug overlay's frame-time graph (bottom right) stays under the white line, and `missed` stays 0.
   - [ ] HOME exits back to Dolphin (**Enter** in Dolphin's default keys), or Start+Z on the GameCube controller.
   - [ ] The debug overlay doesn't warn, bottom left, that there's no SD card or USB drive.
   - [ ] On a Wii with a USB keyboard: the input test says `Keyboard connected`, and in the game ` (or F1) opens and closes the console.

   Dolphin only reads input while its game window has focus, so click it first.

7. **Optional: test on your Wii.** Mount the SD card (open it in the file manager), then run `make sd`. It prints the build version, which the Wii's log starts with (`make sdlog`), so you can tell you tested the new build. Eject the card before taking it out. Or open the Homebrew Channel and use `make run` with `WIILOAD` set (see "Sending builds over Wi-Fi" below).

   After testing, put the card back in your PC and run `make sdlog` to see the log.

8. **Report back**, in the chat or as a comment on the pull request:
   - what worked, what didn't, and what you tested on (Dolphin, or your Wii with which controllers)
   - screenshots help: press **F9** in Dolphin, and they're saved in `~/.local/share/dolphin-emu/ScreenShots/`
   - if a command failed, paste its **whole** output
   - the build version from the bottom of the screen
   - for problems on the Wii, the output of `make sdlog` (the log from the SD card)

## Automated runs

Most checking happens without the Wii: `make test` runs the PC tests (among them `tools/physref`, which runs OpenMW's own movement code on Bullet beside Guar's through 85 scenes (walking, swimming and flying), and on 60 random walks each over land, among clutter, and in and round water, and fails if they part by a thousandth of a unit (`make -C tools/physref survey` walks 300 of each); it needs Bullet with double precision and OpenSceneGraph, `sudo apt install libbullet-dev libopenscenegraph-dev` on Debian or Ubuntu, and says so and skips without them; `make physref` runs it alone; and `tools/dialref`, which runs OpenMW's own dialogue beside Guar's over made-up games (who says what, how much people like the player, the topics in a text, and whole talks with what their answers do; it needs `make scriptc`; `make dialref` runs it alone); `tools/airef`, which runs OpenMW's own actors beside Guar's, 400 who wander and 400 with errands (travelling, following, leading, scripts that change their minds, doors that open into them, a player who walks about and whom they greet) for 3 minutes each, every step the same, then for 6 minutes each with Guar's thinking as seldom as they do in the game, to see that they still do as much; it needs OpenSceneGraph; `make airef` runs it alone, `make -C tools/airef survey` 4,000 of each for 10 minutes); and `tools/itemref`, which runs OpenMW's own inventories beside Guar's: little scripts give, take and count things over a made-up game's people and chests, and then everyone must have the same in the same order (`make itemref` runs it alone)), and `make autotest` runs the game in Dolphin with no window, following scripts in `tests/game/` in a made-up game that `tests/game/make_world.py` writes (no Morrowind files needed):

- `doors.txt`: doors in and out, locked, leading to places the pack doesn't have, swinging, with no collision, onto a floor of 8,192 triangles.
- `walk.txt`: running, strafing, jumping (OpenMW's speeds).
- `physics.txt`: steps of 30 (climbed) and 50 (not), snapping down off a step, jumping onto the 50, ramps of 30° (climbed) and 60° (not).
- `border.txt`: running from one exterior cell into the next and back.
- `eye.txt`: the first-person eye, from a made-up first-person skeleton and a race 1.1 tall: where it is facing different ways and looking up and down, and arriving through a door at a cell's border.
- `menu.txt`: the main menu (the game waits while it's open), Options' tabs, changing and resetting settings, the input test showing what's held, and going to another page and back.
- `scripts.txt`: compiled scripts on the Wii: the globals from the pack, a script run from the console changing them and showing a message, one stopping at a game function that needs an object (the console's runs have none), and a MessageBox with buttons answered with the D-pad and A (MenuMode while it's open, no game time passing, the stick not walking, GetButtonPressed giving the button once).
- `heavyplace.txt`: a heavy place's triangle count leaves out what a script disables (Raven Rock's hidden colony stages).
- `localscripts.txt`: scripts running by themselves: "main" and the start scripts, an object's script every frame (CellChanged, its distance to the player, its height), disabling an object by name, a global script started on an object, a disabled object's script still running, a failing script stopping for good, nothing running in a cell that isn't active, and an object's variables kept on coming back.
- `gametime.txt`: game time running, and the calendar's globals set by the console taken as OpenMW takes them (an hour past 24, a day past the month's end, a month past 11).
- `moves.txt`: moving, turning and scaling: an object's script moving itself (SetPos, Move along its own axes), turning (SetAngle, Rotate), scaling, going back (SetAtStart) and then to another cell (PositionCell), and console-run scripts moving and turning the player and sending them outside (Position) and into Step Room (PositionCell).
- `anim.txt`: models that animate by themselves (AutoPlay): Step Room's swinging banner and sliding box posed every frame while in view, and not when out of it.
- `creatures.txt`: creatures in their idle: Creature Room's (one with its own `.kf`, one bipedal with `xbase_anim.kf`'s) posed every frame while in view, and not when out of it; put on the ground as OpenMW's adjustPosition does (one placed 300 up lands on the floor, a dead one too, one without collision and a flier only go 20 up, each time the room loads).
- `creaturebump.txt`: running into Creature Room's beast stops at its collision box; running through the dead one doesn't (OpenMW turns the dead's collision off).
- `npcs.txt`: NPC Room's NPC is dressed (its race's skinned chest, its record's head), stands in its idle, is put on the ground, and stops you at its box; the dead one isn't drawn yet.
- `wander.txt`: people and creatures walking by themselves, in Walk Room: a creature and an NPC each along its own part of the path grid and back, one who stays and plays idle2, scripts seeing where they are, and everyone still where they'd got to after leaving and coming back.
- `errands.txt`: people with somewhere to go, in Errand Room: one opens a door that swings into him, which holds till he has run out of its way, one goes there and back, two follow you and keep their distance, running when left behind, and one leads you, waiting when you fall behind.
- `orders.txt`: scripts telling people what to do (AITravel, AIWander, AIFollow, AIEscort), on themselves and by name, asking what they're at, someone in another cell taking it up when you get there, and all of it remembered by leaving, saving and loading, the place they wander round too.
- `company.txt`: followers through doors, in Company Room: a friend and who follows them come out with you, someone too far behind doesn't, their scripts run on, who began to follow first keeps closest, one stays outside when you go back in, and both are home again; and PositionCell and Position sending someone to another room and back.
- `sent.txt`: people a script sends somewhere while their own room, or cell outside, isn't loaded: they're there when you come, their script running and following you as they did, saved and loaded, and not at home; one sent to another spot of her own room; one sent to where you stand; and both sent home.
- `farther.txt`: a follower over two borders, till the cell they're from isn't loaded any more, still running in the same step; saved and loaded there, left behind and found again, and home again; loaded once they're home, the one out there is who scripts reach; and a traveller stands still where nothing's loaded, till you come.
- `hello.txt`: people greeting you, in Hello Room: one turns to you and bows as you come near, not again till you've been away, one on his way stops and goes on, and one with nothing to say, or told not to by SetHello, doesn't.
- `talk.txt`: talking to people, in Talk Room: names under the dot, a greeting, topics asked about and learned, choices (with no leaving till one's made), an answer that changes how much they like you and the journal, and other scripts' variables, one that calls a function Guar hasn't, someone who doesn't like you enough, a creature that talks, a script's ForceGreeting, all of it saved and loaded, a talk that goes on when you're sent elsewhere, choices below the window scrolled to, a message from just before a talk, the dead (who don't), someone called on from another room, someone sent off while their room isn't loaded, someone over a border, and a line about the weather, said in a square that counts as outdoors and not in a room.
- `talkpads.txt`: the same window with the buttons really pressed: a Wii Remote pointing at topics in the text and the list, at the choices and at Goodbye, and a GameCube controller's D-pad, triggers, A, B and Start.
- `journal.txt`: the journal, in Talk Room: opened with nothing in it, what a talk brings with its date, topics by their first letter and what was said about them, quests (those over only when asked for, two of one name as one), pages turned from the last to the first, someone who speaks up while it's open, another font, saved and loaded, messages shown over it, what was said about a topic read in one go, long quest names with the one picked always in sight, a mod's pictures twice as large as the game's, and not opened in a talk or while flying.
- `journalpads.txt`: the same window with the buttons really pressed: a GameCube controller's L, R, X, Y, Z and D-pad, and a Wii Remote's -, 1 and 2, and pointing at the words on the book, a letter, a list, and a topic in the text.
- `items.txt`: what people have, in Shop Room: what the player begins with, a trader who gives alms and sells a ring, what's said of it, lines that depend on what you have, her own script's count of your rings and what it gives her, a chest, two people of one record, names there's nothing of; saved, changed, and loaded.
- `oldsave.txt`: a world saved with an older pack, which `make_world.py` writes (`build/autotest/oldsave.gws`; a script finds the `.gws` of its own name beside the pack as the saved world): who can't be shown any more as it has them is home again, and who can, by a part of a cell file of version 8, is out there and does what it says.
- `swim.txt`: swimming and flying, in Pool Room: a fish and a bird keep their heights, look up and down for their way back when they're put elsewhere, the fish falls back into the water, and an NPC in the water, who has nowhere to go, hangs there.
- `movedsolid.txt`: what's solid stops you where it is now: a slab moved aside, across the way, turned round, disabled and enabled by scripts.
- `consolepad.txt`: the console with a controller: opening it from the main menu, typing a line with the on-screen keyboard and running it, the history, deleting, the word keys, and the game not taking the controller meanwhile.
- `controllers.txt`: every controller with its buttons really pressed (GameCube, Wii Remote alone, with a Nunchuk, Classic Controller): the main menu, Options and the input test, the console's on-screen keyboard, walking and jumping, the Wii Remote pointing at the menu, and what prompts call each button.
- `nodata.txt`: started without game data (its line `# no pack`): the input test opens by itself, and goes to the main menu and back.
- `console.txt`: the console's MWScript: `set ... to`, an expression's value, explicit references, errors as OpenMW's console prints them, a missing function, the picked object's functions and script variables, ToggleCollision, and COC and COE from a script.
- `font.txt`: the game's font, from a made-up one Morrowind.ini names: its size and how wide some text is, as OpenMW measures it.
- `loadscreen.txt`: the loading screen, as OpenMW's: a splash picture at the start (the made-up game's `Splash/Splash_Test.tga`), the world as it was behind the box for coe, a door and coc, and the `splash` command.
- `perf.txt`: the `perf` command run twice by a script (`wait perf` waits for it), and every setting it changes to measure put back.

Each script stands in for the controller: it runs console commands, waits for loads, turns, pushes the stick, presses buttons, and checks what happened ("standing", "in cell X", "facing a door to Y", "the feet are in this box"). The commands are listed in `include/scene/autotest.h`. Its presses are actions ("jump"), whichever button that is; a `pad` line (`pad gamecube tap X`) presses the button itself on one of Dolphin's controllers, which `tools/autotest.py` works through named pipes, so the game's own button tables are tested too. `wait at`, `wait height` and `wait playing` wait until an object is somewhere, at some height, or plays an animation, and `print 20` puts the console's last 20 lines in the log. The game prints "autotest: ok …" or "autotest: FAILED …" for each check, and `tools/autotest.py` reports which scripts passed.

`make autotest-shots` runs the scripts in `tests/game/shots/` with Dolphin drawing the game (Vulkan, still with no window), and each `shot <label>` line in them saves a screenshot: they end up as PNGs in `build/autotest/shots/<script>/`, numbered and named after their labels. `tour.txt` walks through the made-up game's places; `font.txt` shows the game's font; `menufont.txt` the main menu and Options in each free menu font; `menu.txt` the menus; `buttons.txt` the hint bar's button icons for each controller; `message.txt` a long script message, wrapped; `consolepad.txt` the console's on-screen keyboard, with each controller's hints; `msgbox.txt` a script's question with four buttons; `skinned.txt` a skinned banner whose lower bone stands turned in its file, drawn bent; `anim.txt` the banner swinging and the box sliding beside it, two pictures half a second apart; `creatures.txt` Creature Room's two creatures in their idle, half a second apart; `npcs.txt` NPC Room's NPC, dressed and in its idle, half a second apart; `walkers.txt` Walk Room's creature and NPC walking; `loadscreen.txt` the loading screen with the splash picture, and over the world (`splash frame`); `overlay.txt` the debug overlay outside and in; `doorprompt.txt` the prompt over a door in two menu fonts; `pages.txt` the model viewer and the input test. Scripted pictures show the console when it's open (the console's own `shot` waits for it to close).

It needs a Dolphin built for this (`dolphin-emu-nogui`, headless). Building one takes about 20 minutes:

```sh
cd ~
git clone --depth 1 --recurse-submodules --shallow-submodules https://github.com/dolphin-emu/dolphin dolphin-src
cd ~/dolphin-src && mkdir -p build && cd build
cmake .. -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_NOGUI=ON -DENABLE_HEADLESS=ON \
  -DENABLE_X11=OFF -DENABLE_EGL=OFF -DENABLE_TESTS=OFF -DUSE_DISCORD_PRESENCE=OFF -DENABLE_AUTOUPDATE=OFF \
  -DUSE_RETRO_ACHIEVEMENTS=OFF -DENABLE_ANALYTICS=OFF
ninja dolphin-emu-nogui
```

In Claude's cloud containers: without libudev, add `-DENABLE_HWDB=OFF -DENABLE_EVDEV=OFF` to the cmake line; devkitPro comes from its Docker image (start `dockerd`, then `docker create --name dkp devkitpro/devkitppc:latest` and `docker cp dkp:/opt/devkitpro /opt/`, with `DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC`); and Dolphin's Vulkan finds Mesa's software driver with `VK_ICD_FILENAMES=/opt/lavapipe/lvp_icd.json`.

Then:

```sh
cd ~/Guar-Morrowind-Wii
DOLPHIN_NOGUI=~/dolphin-src/build/Binaries/dolphin-emu-nogui make autotest
DOLPHIN_NOGUI=~/dolphin-src/build/Binaries/dolphin-emu-nogui make autotest-shots
```

### The real game, in Claude's cloud sessions

The maintainer's own Morrowind files are in a private GitHub repository (`Hobbergib/guar-gamedata`), as one file of its release `data`: the Data Files folder without Video, and Morrowind.ini. They never go in this repository. A cloud session with that repository attached builds the same packs as the maintainer's PC, from the current code:

```sh
python3 tools/gamedata.py fetch    # downloads, checks and unpacks it into ~/.cache/guar/gamedata; prints the Data Files folder
python3 tools/gamedata.py mods     # the recommended mods from git clones at their pinned commits, and the "recommended" profile
python3 tools/converter/guarconv.py pack build --data "DATA FILES" --profile vanilla --out build/realgame/vanilla/guar.pak
python3 tools/converter/guarconv.py pack build --data "DATA FILES" --profile recommended --yes --out build/realgame/recommended/guar.pak
python3 tools/autotest.py --pack build/realgame/vanilla/guar.pak --user build/realgame/dolphin --timeout 1800 tests/realgame/perf.txt
```

`mods` is there because the setup program downloads through GitHub's API, which cloud sessions may not reach. Scripts for the real game are in `tests/realgame/`: `perf.txt` runs `perf` at four places (Balmora, Vivec's slowest spot, the Bitter Coast, Raven Rock), facing north, east, south and west at each; its results are in Dolphin's copy of the log, `build/realgame/dolphin/Load/WiiSDSync/guar/logs/guar.log`. Dolphin counts what's drawn as the Wii does (objects, triangles, lists), but its times aren't the Wii's and its GPU counters read 0.

`sweep.py` goes to every interior (`coc`), every exterior cell (`coe`) or everywhere a door leads (as going through it does) and checks the player lands standing, starting a fresh Dolphin after a failure (about 10 minutes for the first two, 25 for the 3,610 doors; `--start` and `--limit` split them between several):

```sh
python3 tests/realgame/sweep.py interiors --pack build/realgame/recommended/guar.pak --data "DATA FILES"
python3 tests/realgame/sweep.py exteriors --pack build/realgame/recommended/guar.pak --data "DATA FILES"
python3 tests/realgame/sweep.py doors --pack build/realgame/recommended/guar.pak --data "DATA FILES"
```

Three interiors are expected to fail, as they would in OpenMW: `Solstheim, Thirsk` (see "Places to go"), and two test cells no door leads to, `ken's test hole` and `Solstheim`, where OpenMW's rule puts you at the first object's origin (inside a foundation, and inside a statue). Of the doors, Thirsk's, and the two from Raven Rock's supply ship, whose deck isn't there until its quest: the player falls into the sea, in OpenMW too.

`talks.py` talks to people in places picked by chance (`--places`, `--seed`: about a minute for 24), asks each a few things, and says how long a talk takes to be ready, which functions the answers call that Guar hasn't, and what the log complains of:

```sh
python3 tests/realgame/talks.py --pack build/realgame/vanilla/guar.pak --data "DATA FILES" --places 24 --seed 3
```

`firstquest.txt` plays the main quest's first steps by talking (Caius Cosades, Hasphat Antabolis and back), as far as Guar goes; the console gives what has to be fetched. Run it whenever something a talk does changes:

```sh
python3 tools/autotest.py --pack build/realgame/vanilla/guar.pak tests/realgame/firstquest.txt
```

`creatures.txt` (`--shots DIR`) looks around three places with many creatures (rats in Vivec's St. Delyn Underworks, rats and liches in Old Mournhold's Abandoned Crypt, fabricants and centurions in Bamz-Amschend), with `anim` in the log saying how many kinds were posed.

`deadnpc.txt` (`--shots DIR`) photographs Ralen Hlaalo lying dead in his manor, from the south and from straight above, to compare with OpenMW's (below).

#### Comparing with OpenMW

When a picture looks wrong, OpenMW's own picture of the same place settles it. A cloud session can take one: Ubuntu's OpenMW (0.48) runs on Mesa's software OpenGL in a virtual screen, fed the same game files, and the console is typed into with xdotool:

```sh
sudo apt-get install -y openmw xvfb xdotool imagemagick
/usr/games/openmw-iniimporter -i "$HOME/.cache/guar/gamedata/Morrowind/Morrowind.ini" -c ~/.config/openmw/openmw.cfg
printf 'data="%s"\ncontent=Morrowind.esm\ncontent=Tribunal.esm\ncontent=Bloodmoon.esm\n' "$HOME/.cache/guar/gamedata/Morrowind/Data Files" >> ~/.config/openmw/openmw.cfg
Xvfb :5 -screen 0 854x480x24 &
DISPLAY=:5 LIBGL_ALWAYS_SOFTWARE=1 /usr/games/openmw --skip-menu --start "Balmora, Hlaalo Manor" --no-sound &
```

About a minute after the cell has loaded (it takes about 6.5 GB of memory: run nothing big beside it), open the console (`xdotool key grave`), type the commands (`xdotool type "player->setpos z 75"`, then `xdotool key Return`), close it, and take the picture (`xwd -root -silent | convert xwd:- picture.png`). `tcl`, `player->setpos x|y|z`, `player->setangle x 89` (straight down) and `player->setangle z 0` (north) put the camera where a Guar script's `SetPos` and `view 0 -89` put it. OpenMW picks a corpse's death at random, so make it play the one Guar shows: `"ralen hlaalo"->playgroup death1 1`. A corpse in the cell `--start` names always gets the same death, whatever `--random-seed` says: that cell loads before the world's generator is seeded.

`shots.txt` is a screenshot tour of the real game (`--shots DIR`, drawn with Vulkan). On a machine without a graphics card, Dolphin's Vulkan runs on Mesa's software driver (lavapipe), which needs more separate pieces of memory than Linux allows a program: without `sudo sysctl -w vm.max_map_count=2000000` first, it stops with a segmentation fault after a few places. A fall with nothing to land on leaves the player flying (Guar's safety net), which carries over to the next `coc` as `tcl` does, so a script visiting many places should start a fresh run after one.

A script also runs on the Wii or in your own Dolphin: copy it to the SD card as `guar/autotest.txt` (and the made-up game's pack, `build/autotest/guar.pak`, as `guar/data/guar.pak`, for the scripts in `tests/game/`). The game ignores the controller until the script ends, then exits, so take the file off the card afterwards to play.

## Setting up a card in one step

`guarconv install` does what a player's setup does: it copies the build (`guar.dol`, as `make` leaves it) and `hbc/` to `apps/guar/`, builds the pack straight into `guar/data/`, and converts the music if ffmpeg is installed, so it replaces `make sd` and `make sddata` together. It lists the cards and drives it finds and asks which; or name one:

```sh
cd ~/Guar-Morrowind-Wii
make
python3 tools/converter/guarconv.py install --drive /run/media/$USER/WII
```

## Sending builds over Wi-Fi

With the Wii on the same network as the PC, a new build can go over Wi-Fi instead of on the SD card. Only the build (`guar.dol`) goes this way. A rebuilt pack still goes on the card with `make sddata`, and so do the logs, read with `make sdlog`.

1. Find the Wii's IP address in your router's list of connected devices (the Homebrew Channel may also show it along the bottom of its screen once its network is up). Giving the Wii a fixed address in the router's settings saves looking it up again. Then open the Homebrew Channel on the Wii.
2. Once, on the PC, save the address (use your Wii's):

   ```sh
   echo 'export WIILOAD=tcp:192.168.1.50' >> ~/.bashrc
   source ~/.bashrc
   ```

3. Each time, with the Homebrew Channel open:

   ```sh
   cd ~/Guar-Morrowind-Wii
   git pull
   make run
   ```

   It starts on the Wii straight away. The build sent this way isn't kept: next time the Homebrew Channel starts the copy on the card (`make sd` updates that).

`make wiicheck` checks the Homebrew Channel is listening without sending anything (it answers in a few seconds). If `make run` stops at "connecting to ..." (it gives up after a minute), check these in order:

1. The Homebrew Channel is open on its main screen, not inside an app, and has been open a few seconds (it starts its network after it opens).
2. The address answers: `ping -c 3 192.168.1.50` (your Wii's address). No answer means the address is wrong or has changed (look in the router's device list again), or the two can't see each other.
3. The PC and the Wii are on the same network: `ip -4 addr | grep inet` shows the PC's address, and the first three numbers should match the Wii's (192.168.2.x and 192.168.2.y). A guest network, or a second router or mesh point, can keep them apart.
4. If ping answers but sending still hangs, the Homebrew Channel isn't listening: restart it, or the Wii.

A weak signal makes sending slow, not stuck at connecting. Until it works, `make sd` still does the job.

## Places to go

Open the console (` on the USB keyboard, or **Console** in the main menu to type with the controller: see "Debug console" in [development.md](development.md)) and type one of these. `coe x y` goes to an exterior cell (you land in its middle); `coc "name"` goes to an interior (part of the name works too, and `cells <text>` lists the interiors that match).

| Place | Command | Why it's on the list |
|---|---|---|
| Seyda Neen | `coe -2 -9` | where Guar starts (Options, `game.start`, can start in the Census office instead) |
| Balmora | `coe -3 -2` | many draw calls (1,340 in one cell) |
| Vivec, St. Delyn | `coe 3 -12` | big city cantons |
| Vivec, Temple | `coe 3 -13` | |
| Vivec, its slowest spots | `coe 3 -11` | lamps and huge canton meshes: the slowest at 60 fps |
| Ebonheart | `coe 1 -13` | heavy 3x3 |
| Ald-ruhn | `coe -2 6` | |
| Bitter Coast | `coe -6 -4` | heavy 3x3, trees |
| Molag Mar Region | `coe 8 0` | lava |
| Raven Rock (Solstheim) | `coe -24 19` | the heaviest 3x3 in the game |
| Raven Rock, west half | `coe -25 19` | |
| Seyda Neen, Census and Excise Office | `coc "Seyda Neen, Census and Excise Office"` | the first interior |
| Seyda Neen, Shop | `coc "Seyda Neen, Shop"` | |
| Balmora, Guild of Mages | `coc "Balmora, Guild of Mages"` | Estirdalin walks about downstairs |
| Seyda Neen, Arrille's Tradehouse | `coc "Seyda Neen, Arrille's Tradehouse"` | Arrille and, upstairs, Elone: people to talk to |
| Balmora, Caius Cosades' House | `coc "Balmora, Caius Cosades' House"` | the main quest's first talk |
| Ebonheart, Hawkmoth Legion Garrison | `coc "Ebonheart, Hawkmoth Legion Garrison"` | |
| Mournhold, Great Bazaar | `coc "Mournhold, Great Bazaar"` | Tribunal |
| Mournhold, Craftsmen's Hall | `coc "Mournhold, Craftsmen's Hall"` | Tribunal |
| Old Mournhold: Temple Gardens | `coc "Old Mournhold: Temple Gardens"` | Tribunal, large ruin |
| Vivec, St. Delyn Underworks | `coc "Vivec, St. Delyn Underworks"` | rats, and planks bobbing on the water |
| Old Mournhold: Abandoned Crypt | `coc "Old Mournhold: Abandoned Crypt"` | Tribunal: rats and liches (bipedal creatures, `xbase_anim.kf`'s idle) |
| Bamz-Amschend, Hearthfire Hall | `coc "Bamz-Amschend, Hearthfire Hall"` | Tribunal: fabricants and Dwemer centurions |
| Solstheim, Thirsk | `coe -19 23`, then in through the mead hall's door | Bloodmoon. `coc "Solstheim, Thirsk"` lands outside the hall, in nothing (OpenMW's own search picks the same spot: the first door leading in is the one used while the hall is rebuilt), and Guar puts you back flying after 10 s |
| Fort Frostmoth, General Quarters | `coc "Fort Frostmoth, General Quarters"` | Bloodmoon |

On the PC, `python3 tools/converter/guarconv.py budget` lists the heaviest places with their commands.

Finding the way outside: the cell page's title shows the cell and which way you face ("Exterior -2, -9, facing north"). Going north raises the second number, going east the first; one cell is 8192 units. From Seyda Neen (-2, -9), Balmora (-3, -2) is 7 cells north and 1 west.

## The picture's width

`video.width` (704) is how wide the picture is on the TV, out of the 720 pixels of a TV line. At 704 it fills the picture as the 3D view assumes. libogc's own 640 is about 9% narrower, which squeezed everything a little and made turning while looking down wobble. If the sides of the picture are cut off on your TV, try `set video.width 680`; `set video.width 640` shows the old width, to compare.

## Walking and flying

The cell page walks: the stick (or D-pad) moves, and the C-stick or the pointer looks. As in OpenMW, you run or walk by a switch (`input.always_run`, on; `set input.always_run 0` walks) and the stick's push sets the speed. Jump with X on the GameCube controller, C on the Nunchuk, or X on the Classic Controller. Face a door (the dot in the middle of the screen on it, within a few steps): its name and where it leads show under the dot, and A goes through. Doors inside that lead nowhere swing open with A, and shut with A again. Locked doors say "Locked". If a door can't be used, look at it, type `face` in the console, and send the log: it lists everything the middle of the view passes. The view bobs a little with each step, as OpenMW's head bobbing (`set camera.head_bobbing 0` turns it off; `camera.head_bobbing_height`, `_step`, and `_roll` tune it). `tcl` in the console turns collision off to fly (R/L or 2/1 up and down, hold A for speed) and on again to walk. After `coe` or `coc` you stand once the cell has loaded. The line under the stats says "Walking" (or "falling") and how many triangles are near you.

**A hole in the floor:** if you fall through somewhere, fly back with `tcl` to just above the spot and type `below` in the console. The log (`make sdlog`) then lists what collides under you: the land's height, and each object's triangles with its model and height. Falling for 2 seconds logs the same for where you last stood.

**The console's MWScript:** anything that isn't one of Guar's console commands is MWScript, as in OpenMW's console: `player->GetPos x`, `"chest_01"->Disable`, `set GameHour to 12`, `StartScript SomeScript`; typing a variable or an expression (`GameHour`, `TestCount + 1`) prints its value. Look at an object and type `pick` to select it: lines then work on it (`GetPos z`, `Disable`) and can use its script's variables by name. Errors print as OpenMW prints them.

**Scripts:** with scripts in the pack (`make scriptc` before `guarconv pack build`), the objects' scripts and the global ones run by themselves. `scripts` in the console lists the global scripts (running or stopped, and the object each was started on), how many objects' variables are kept and the memory they take, and how long the last frame's scripts took (and the longest since `scripts` was last typed; the log has it too). A script that stops with an error says so in the console and the log (lines with "script"), and doesn't run again for that object. A script that stops at a function Guar doesn't have yet names it, and `scripts` lists the missing functions that stopped the most scripts (or that a talk's answer went on past). `script <id>` runs one once from the console, with no object; `global <name> [value]` shows or sets a global (`global GameHour` shows the time of day; setting it moves time as a script would). On the PC, `python3 tools/converter/guarconv.py scripts check` lists the functions the game's scripts call that Guar doesn't have yet (`--functions`: all of them).

**Stutters:** where the game stutters (loading as you teleport or fly fast), type `hitches` in the console: it lists the slowest frames since it was last typed (and the count over the frame's budget), each with what took its time: `scripts`, `settling` (creatures put on the ground), `moving` (you), `thinking` (what creatures and people do next, and their steps), `posing` (their skeletons), `streaming`, `draw 3D`, `GPU wait` and so on. The log has the same lines (`make sdlog`, lines with "hitch"), and at exit the whole run's slowest. Frames behind a loading screen or in a talk don't count: nothing moves then.

**Talking:** look at someone within a few steps and their name shows under the dot; A talks to them. Up and down pick a topic (the triggers go five at a time), A asks, B says goodbye; left and right, or the second stick, scroll what's been said; a Wii Remote can point at topics, in the text too. When they ask you something, up and down pick your answer. `talk fargoth` in the console talks to anyone near, by their ID, and `talk end` ends a talk; `talk` alone says how many quests, journal entries and topics there are, and `ws` how many people have talked to you. Everything said is in the log (`make sdlog`, lines with "talk"), with how long each talk took to be ready.

**The journal:** L on a GameCube controller, - on a Wii Remote or Classic Controller. It opens at the last pages; left and right (or the triggers) turn them. X (1 on a Wii Remote) shows the quests and Y (2) the topics people have told you about, by their first letter: up and down pick, A opens, B goes back. Z (-) lists the quests that are over too. A Wii Remote can point at everything in it. To see something in it quickly, in the console: `Journal "A1_1_FindSpymaster" 1`.

**People and creatures:** `actors` in the console says how many are round you, how many are walking, and what the last second cost: how often they thought, how long that took a frame, and the slowest thought since it was last typed (whose, and how much of it was finding what's near and how much moving). `actors list` names each, with what it's doing, what it plays, where it is and how far off. `set actors.think 0` stops them all where they are.

## What a cell collides with

`python3 tools/converter/guarconv.py pack collision converted/data/guar.pak "Census and Excise"` lists a cell's models with their collision triangles (or why they have none) and the objects near where the cell starts, from the pack alone. For an exterior: `... guar.pak -- -2,-9`.

`python3 tools/converter/guarconv.py data start "Census and Excise"` says where an interior starts (a new game, `coc`) as OpenMW finds it, which door that comes from, and every door leading in and out. It reads the game's files, like `data uses`.

## Checking every NPC at once

Instead of visiting NPCs one by one, the PC can check every dressed NPC in a pack and draw them all to web pages:

```sh
cd ~/Guar-Morrowind-Wii
python3 tools/converter/guarconv.py npcs check --pack converted/data/guar.pak --profile recommended --sheets ~/guar-npcs
xdg-open ~/guar-npcs/index.html
```

(use the pack you installed: the one on the card is `/run/media/$USER/WII/guar/data/guar.pak`, and `--profile` is the one it was built with; leave `--profile` out for the game alone). It lists any NPC with a piece far from its body (floating armor), with the `coc`/`coe` command to go and look, and ends with how many it found. Without `--sheets` it takes about a minute; the pictures take a few more. The pages show the flagged ones first, outlined in red, then everyone by name; each picture says who wears that look and where to find them.

## Changing objects (world state)

Until scripts and the player can, debug commands change placed objects through the world state. Aim the middle of the screen at an object, then: `pick` says which object it is; `disable` hides it; `enable` shows the last picked object again; `nudge x y z` moves it by that many units (`nudge 0 0 200`: up 200); `unmove` puts it back. `ws` says how many objects are changed; `ws save` writes them to `guar/saves/world.gws` on the data drive, `ws load` reads them back, `ws clear` forgets them all.

## Measuring a slow place

When somewhere on the Wii is slow (the frame-time graph climbs past its lines, `missed` climbs):

1. Stand still where it's slow and open the console (` on the USB keyboard).
2. Type `perf` and press Enter. The console closes, the loading finishes, and the camera holds still while the view is drawn thirteen ways, 40 frames each (15–30 seconds). Don't touch the controls until the console opens again.
3. The console shows the results: for each way, the average milliseconds a frame (and the change from drawing everything), split into CPU and GPU, then the GPU's own counters. `make sdlog` afterwards shows it all in the log, with where you stood, and fetches a screenshot of the view it measured.
4. Do it from two or three spots (looking at the busiest part, and away from it).

To measure the same 16 views Claude measures in Dolphin (four places, four directions each), let a script do it: with the card in the PC,

```sh
cd ~/Guar-Morrowind-Wii
cp tests/realgame/perf.txt /run/media/$USER/WII/guar/autotest.txt
```

(if the card has another name, put it in place of `WII`). Start Guar on the Wii and leave the controller alone: it goes to each place, measures, and exits by itself after a few minutes. Back on the PC, save the results and take the script off the card so the game plays normally again:

```sh
cd ~/Guar-Morrowind-Wii
make sdlog > ~/perf-results.txt
rm /run/media/$USER/WII/guar/autotest.txt
```

On the PC, `python3 tools/converter/guarconv.py budget --cell X Y --top 25` (the `coe` numbers) lists the models that make up that place's triangles, heaviest first.

## Screenshots

Type `shot` in the console (it closes, and the next frame is saved), or press **F12** on the USB keyboard. `perf` takes one by itself. Each is saved as a PNG on the Wii's drive, in `guar/screenshots/` (`shot-001.png`, `shot-002.png`, ...), shaped as the TV shows it, so you can open them straight off the card on any computer or phone. The log says when each is saved and how long it took (well under a second in Dolphin; the game keeps running meanwhile). To move them to the PC in one go,

```sh
cd ~/Guar-Morrowind-Wii && make sdlog SD=/run/media/user/WIIUSB
```

shows the log, then moves the pictures to `~/Guar-Morrowind-Wii/shots/`, each listed with what it shows, numbered on from those already there, and removes them from the drive (and the old `guar/logs/shots.bin`, which earlier builds saved raw pictures into). Attach the PNGs to your message. They're pictures of the game, so they stay out of git (`shots/` is ignored).

**Clean pictures** (for the README, or to show someone): hide the debug overlay first (**Z + D-pad Down** on a GameCube controller, **1 + 2** on a Wii Remote, **ZL + ZR** on a Classic Controller). On the cell page that hides all the text too, apart from the name of a door or a person you look at, messages, and the dot mid-view. In Dolphin, **F9** takes a picture at Dolphin's own resolution (sharper than the Wii's), saved in `~/.local/share/dolphin-emu/ScreenShots/`; the README's are at the Wii's own, as `shot` saves them. The light comes from the south, so a view to the north is the bright one, and flying (`tcl`) hides the dot. To play the real game in Dolphin, tick **Config > Wii > SD Card Settings > Enable Folder Synchronization** once, then:

```sh
cd ~/Guar-Morrowind-Wii
python3 tools/converter/guarconv.py install --drive ~/.local/share/dolphin-emu/Load/WiiSDSync
make dolphin
```

## When a build fails

- **`make` stops with an error:** run `make doctor` first. If it's all `[ ok ]`, paste the full output of `make clean && make`.
- **Dolphin shows an error or a black screen:** note the exact message. Dolphin's log (View > Show Log) can help.
- **It worked before and now doesn't:** say which branch or commit worked. `git log --oneline -5` shows the latest commits.
