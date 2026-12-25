# Working on Guar

Setting up a PC to build Guar, running it in Dolphin and on a Wii, the debug console, and the converter's commands. Players need none of this: [install.md](install.md) is theirs.

## Repository layout

```
source/            engine code (Wii), C
  core/            memory arenas, storage, the pack, log, console, settings
  gfx/             video, GX state, 2D drawing, text, screenshots
  input/           controllers and action mapping, swings, pointer
  physics/         OpenMW's movement solver, box sweeps, collision trees
  scene/           cells, land, models, the asset cache, doors, the player, pages
  world/           cell slots (streaming), the world state
  audio/           music
include/           engine headers, mirroring source/
data/              small files embedded into the binary
hbc/               Homebrew Channel metadata: meta.xml, and icon.png (128×48) once it's added
tools/converter/   the converter (Python, standard library only)
tools/autotest.py  scripted runs of the game in Dolphin
tests/host/        PC-side unit tests for engine code (C)
tests/game/        the made-up game and scripts for those runs
docs/              design notes and guides
```

## Setup

These steps are for **Arch Linux** (and Arch-based distros like EndeavourOS and Manjaro). Everything comes from `pacman`: the official Arch repositories plus devkitPro's own repository, which provides the Wii compiler. **Nothing from the AUR is needed.**

### What you're installing

| Program | Package | Why |
|---|---|---|
| Wii compiler, libogc, `wiiload`, `elf2dol` | `wii-dev` (devkitPro repo) | Builds `guar.dol` and sends it to a Wii |
| make, gcc | `base-devel` | Runs the build; compiles the PC-side tests |
| git | `git` | Gets this repository |
| Python 3.9+ | `python` | The data converter and its tests |
| Dolphin | `dolphin-emu` | Wii emulator, for testing without hardware |

### 1. Official packages

```sh
sudo pacman -S --needed base-devel git python dolphin-emu
```

### 2. devkitPro (the Wii compiler)

devkitPro is not in the Arch repositories, so you first add their signing key and their repository to pacman.

**Trust devkitPro's signing key:**

```sh
sudo pacman-key --recv BC26F752D25B92CE272E0F44F7FD5492264BB9D0 --keyserver keyserver.ubuntu.com
sudo pacman-key --lsign BC26F752D25B92CE272E0F44F7FD5492264BB9D0
sudo pacman -U https://pkg.devkitpro.org/devkitpro-keyring.pkg.tar.zst
```

**Add their repositories to the end of `/etc/pacman.conf`:**

```sh
sudo tee -a /etc/pacman.conf > /dev/null <<'EOF'

[dkp-libs]
Server = https://pkg.devkitpro.org/packages

[dkp-linux]
Server = https://pkg.devkitpro.org/packages/linux/$arch/
EOF
```

**Install the Wii development tools:**

```sh
sudo pacman -Syu
sudo pacman -S wii-dev
```

When pacman asks which members of `wii-dev` to install, press Enter to take all of them.

`wii-dev` sets `DEVKITPRO` and `DEVKITPPC` for new login sessions. Either **log out and back in**, or load them into your current terminal:

```sh
source /etc/profile.d/devkit-env.sh
```

If anything in this step fails, devkitPro's own guide is at <https://devkitpro.org/wiki/devkitPro_pacman>.

### 3. Get the code and check your setup

```sh
git clone https://github.com/Hobbergib/Guar-Morrowind-Wii.git
cd Guar-Morrowind-Wii
make doctor
```

`make doctor` lists anything that's missing, with the command that fixes it.

**If `git clone` asks for a username and password:** the repository is private. GitHub doesn't accept account passwords for git, so sign in with the GitHub CLI instead:

```sh
sudo pacman -S github-cli
gh auth login                # choose GitHub.com, HTTPS, "Yes" to authenticate git, then log in with a web browser
gh repo clone Hobbergib/Guar-Morrowind-Wii
```

### Other operating systems

- **Windows:** use devkitPro's graphical installer and pick the Wii tools. Build from the "MSys2" shell it installs.
- **macOS and other Linux distros:** install devkitPro pacman and then `wii-dev`.
- **Dolphin:** download it from <https://dolphin-emu.org>.

Both devkitPro installs are described at <https://devkitpro.org/wiki/Getting_Started>.

## Build and run

```sh
make            # builds guar.dol
make dolphin    # builds and opens it in Dolphin
make run        # builds and sends it to a Wii running the Homebrew Channel
make package    # builds dist/apps/guar/ for an SD card
make clean      # deletes build output
```

Don't want to build? Every push is built by GitHub Actions. Open the repository's **Actions** tab, pick the latest successful run, and download the `guar-hbc` artifact. It contains `apps/guar/`, ready for an SD card, and `boot.dol` inside it opens in Dolphin.

### In Dolphin

1. Run `make dolphin`. You can also start Dolphin yourself and use **File > Open** on `guar.dol`.
2. Set up controllers under **Controllers**:
   - **GameCube Port 1:** Standard Controller. Map a gamepad or keys under **Configure**.
   - **Wii Remote 1:** Emulated Wii Remote. Under **Configure**:
     - **Point** follows your mouse cursor by default.
     - The **Extension** dropdown attaches a Nunchuk or Classic Controller.
     - To test swings without a real remote, map keys to **Swing** (Up, Down, Left, Right, Forward) on the **Motion Simulation** tab.
   - **Real Wii Remote:** needs Bluetooth passthrough or a Mayflash DolphinBar. See Dolphin's wiki.
3. Exit with HOME on the Wii Remote (the **Enter** key in Dolphin's default mapping), or Start+Z on the GameCube controller.

Dolphin's default keyboard mapping for the Wii Remote:

| Wii Remote | Key |
|---|---|
| Pointer | mouse |
| A / B | left / right click |
| D-pad | arrow keys |
| 1 / 2 | `1` / `2` |
| − / + | `Q` / `E` |
| HOME | Enter |
| Nunchuk stick | `W` `A` `S` `D` |
| Nunchuk C / Z | Left Ctrl / Left Shift |

The Wii Remote's pointer, motion, and swings switch on about a second after it connects. That gives a Nunchuk or Classic Controller time to set up first.

If you use the Flatpak version of Dolphin: `make dolphin DOLPHIN="flatpak run org.DolphinEmu.dolphin-emu"`.

### On a real Wii

Your Wii needs the **Homebrew Channel**. If it doesn't have it yet, follow <https://wii.hacks.guide>.

**From an SD card** (always works):

1. Put the card in your PC and open it in the file manager, so it's mounted. Use a FAT32 card.
2. Run `make sd`. It builds, copies the app to `apps/guar/` on the card, and prints the build version it copied. If your card isn't named `WII`, give its path: `make sd SD=/run/media/$USER/NAME`. (Or run `make package` and copy `dist/apps/guar/` to `apps/guar/` on the card yourself.)
3. Eject the card in the file manager, put it in the Wii, open the Homebrew Channel, and start **Guar**.
4. Check the build version at the bottom of the screen matches the one `make sd` printed. If it doesn't, the copy didn't reach the card.

**The build and the converted game together** (what a player's setup does): `python3 tools/converter/guarconv.py install --drive /run/media/$USER/WII` copies the app and builds the pack and the music straight onto the card ([testing.md](testing.md), "Setting up a card in one step").

After a run, `make sdlog` shows the log from the card (`guar/logs/guar.log`).

**App icon:** the Homebrew Channel shows `hbc/icon.png`, a 128×48 PNG; `make sd` says whether it found one. It goes in the repository, so every build and release carries it (it's made from a screenshot of the game: the maintainer's call, see `docs/status.md`).

**Over Wi-Fi** (faster for testing changes):

1. Connect the Wii to the same network as your PC and open the Homebrew Channel.
2. Find the Wii's IP address in your router's list of connected devices.
3. Send the build:

   ```sh
   export WIILOAD=tcp:192.168.1.50   # your Wii's IP
   make run
   ```

   It starts on the Wii straight away. [testing.md](testing.md) has the details ("Sending builds over Wi-Fi").

### The input test

**Start** or **+** opens the main menu, and **Input test** there shows what the controllers send. Without game data Guar starts in it.

![The input test](images/input-test.png)

- **Along the top**, the kinds of controller. The one you used last is framed, and those that aren't connected are dim.
- **On the left**, what the buttons do, each with its button on that controller, framed while you hold it. A dash means the controller has no button for it.
- **On the right**, the sticks, an attack charging, the last attack and how strong it was, and where the pointer is (`edge` when it points past the screen, `held` while a swing keeps it still).
- **At the bottom**, the GameCube ports in use, the keyboard, and with a Wii Remote how many reports a second it sends, its strongest motion in the last second and the last swing (in g, 1 being the pull of gravity).

**Start** or **+** goes back to the main menu. Every other button is only shown, except HOME, which exits Guar as it does everywhere, and so do Start and Z together on a GameCube controller.

| To try | GameCube | Wii Remote (+ Nunchuk) | Classic |
|---|---|---|---|
| Move | Control stick | Nunchuk stick | Left stick |
| Look | C-stick | Point toward the screen edges | Right stick |
| Attack | Hold and release R | Hold and release B (or swing, with `input.motion_attacks` on) | Hold and release R |
| Pointer | | Point at the screen | |

- **Swings** (with `set input.motion_attacks 1`): side to side is a slash, downward is a chop, and upward is a thrust. Pushing toward or away from the screen does nothing. Harder swings are stronger.
- **Button attacks:** the direction you're moving picks the attack, like in Morrowind. Holding longer fills the charge bar.

### The debug overlay

Text in the bottom corners, drawn pixel for pixel like a PC's text mode. Show or hide it with **Z + D-pad Down** (GameCube), **1 + 2** (Wii Remote), or **ZL + ZR** (Classic); the choice is remembered. The menus hide it.

- bottom left: memory arenas (how much is used, of how much, and the most ever used), and a warning when there's no SD card or USB drive to save to
- bottom right: draw calls per frame; frames a second and missed frames (in red when there are any); CPU and GPU time; the min, average and max frame time of the last two seconds
- under that, a graph of the last two seconds of frames, newest on the right:
  - blue is CPU time, orange (on top) is time waiting for the GPU
  - the white line is the 60 fps budget (16.7 ms), the gold line the 30 fps budget

### Debug console (USB keyboard)

Plug a USB keyboard into the back of the Wii and press **`** (the key left of 1) or **F1** to open the console. **Esc** closes it. Its text is Go Mono Bold, a free monospace font, anti-aliased (smoother on a TV than the overlay's pixel font; `tools/make_consolefont.py` bakes it, license in [docs/licenses/GoFont.txt](licenses/GoFont.txt)).

| Command | What it does |
|---|---|
| `help` | List commands |
| `get swing` | Show the swing settings, their ranges, and what they do (`get` alone lists everything) |
| `set swing.start_g 1.6` | Change a setting right away |
| `reset swing.start_g` | Put one setting back (`reset all` for everything) |
| `changed` | List the settings you've changed (they're also marked with `*` in `get`) |
| `storage` | Show which SD card or USB drive holds the `guar` folder |
| `keyboard off` | Stop the keyboard driver until you restart (for tracking down problems) |
| `clear` | Clear the output |

Editing works like a normal text box: Left, Right, Home, and End move the cursor, and Backspace and Delete remove text. Held keys repeat (`get keyboard` shows the timing). Up and Down recall earlier commands. Page Up and Page Down scroll the output a page (the keypad's too), Shift+Up and Shift+Down a line, and Ctrl+Home and Ctrl+End go to the oldest and newest of the 512 lines kept; scrolled back, the view stays on its lines while more are printed (it says how many are below) until a command runs. Log messages show up in the console too. A line can be up to 255 characters; it scrolls sideways.

**Without a keyboard** (and in Dolphin on Linux or macOS, which don't pass keys to the game): open the main menu (Start or +) and pick **Console**. An on-screen keyboard opens under it. The D-pad or the Wii Remote's pointer moves between keys and **A** types one. **B** deletes, **1** and **2** (**L** and **R**, **ZL** and **ZR**) go through the commands typed before, the stick scrolls the output, and **Jump** (X on a GameCube or Classic Controller, C on a Nunchuk) runs the line, as the on-screen **Enter** does. **Start** or **+** closes it. HOME doesn't exit Guar while it's open. In Dolphin, beware: its default keys put the Wii Remote's HOME (which exits Guar) and the GameCube controller's Start on **Enter**, so pressing Enter out of habit closes the console, and a second press exits; map HOME to another key in Dolphin (**Controllers**, Wii Remote 1, **Configure**) to be safe. The bottom row has whole words: `coc "`, `coe`, `tcl`, `pick`, `player->`, `set` and `to`. While it's open the game doesn't take the controller.

### Settings and logs

Guar keeps its files in a `guar` folder on the SD card or a USB drive (USB if both have one). It makes the folder on the SD card the first time. A USB drive needs FAT32 on its first partition: exFAT and NTFS can't be read, and drives set up with tools like Ventoy (exFAT) are skipped.

- `guar/settings.cfg`: settings you've changed in the console, saved straight away. It's plain text, so you can also edit it on your PC: one `key = value` per line. Delete it to go back to the defaults.
- `guar/logs/guar.log`: what happened during the last run. The run before is kept as `guar.prev.log`. Include it when reporting a problem.

`storage` in the console says which device is in use. In Dolphin the SD card is an image file. To see its files, tick **Config > Wii > SD Card Settings > Enable Folder Synchronization**; after Dolphin closes, they're in `~/.local/share/dolphin-emu/Load/WiiSDSync/`. Dolphin's log window (**View > Show Log**, with **OSReport** ticked under Log Types) shows the log live.

Dolphin can emulate a USB keyboard (Config > Wii > Connect USB Keyboard), but only its Windows version reads the keys. On Linux, use a real Wii.

### Cells

With a pack built (see "Model viewer" below for the commands), the game opens on a **cell**: the Census and Excise Office in Seyda Neen, where the game starts, with every placed object the converter handles so far. Fly around it:

| Input | GameCube | Wii Remote (+ Nunchuk) | Classic |
|---|---|---|---|
| Move | Control stick or D-pad | D-pad, or the Nunchuk stick | Left stick or D-pad |
| Look | C-stick | Point toward the screen edges | Right stick |
| Up / down | R / L | 2 / 1 | ZR / ZL |
| Faster | Hold A | Hold A | Hold A |

With a USB keyboard, the console goes elsewhere: `coc "Balmora, Guild of Mages"` (any interior; part of the name works too: `coc guild of mages`), `coe -2 -9` (an exterior cell: outside, the 3×3 of cells around you loads in the background as you fly, so new cells appear a second or two after you cross into them), and `cells guild` lists interiors with "guild" in their names. **Start** or **+** opens the main menu, which goes to the model viewer.

Lamps, candles, and other lights light what's around them (up to seven per object), and interiors have their own fog. Not drawn yet: creatures and people, particles and other effects, sky and water; lights don't flicker yet, and objects that quest scripts keep hidden in the game still show.

Settings for this page (console `set`, saved in `settings.cfg`): `video.world_fps` (frames a second here: 60 by default; 30 gives an even pace where the Wii can't keep up; other pages run at the TV's rate), `video.fallback_30` (on: where 60 keeps missing, an even 30 until there's room again; the overlay says "(fail-safe)"), `view.distance` (how far you see, 6144 by default; fog ends there), `view.short_distance` (how far you see at most near heavy places like Raven Rock and in Solstheim's snowy regions, 3072, eased in and out as you come and go; a place is heavy when the 3x3's objects have more than `view.heavy_triangles`, 500000, triangles), and the debug toggles `render.textures`, `render.lighting`, `render.point_lights` (lamps and fires; off leaves the sun and ambient light), `render.max_point_lights` (the most lamps and fires lighting one object, the strongest kept, 3), `render.fog` (`set render.fog 0` turns fog off), `render.terrain` and `render.objects` (the land and the placed objects), `render.geometry` (off: objects send their state but no triangles, for timing), `render.culling` (off: objects outside the view are drawn too, to find wrongly culled ones), `render.viewport` (the share of the screen's width and height the 3D view fills, for timing), `render.clipping` (the GPU's clipping, used only for what crosses the view's edges; off turns it off for everything, for timing, and can draw wrongly), `render.wireframe` (triangle edges as lines), and `render.blend_cutouts` (soft-edged leaves, with halos where they overlap; off by default). Where the frame time goes in a slow place: stand still and type `perf`; the console closes, the view is drawn thirteen ways in 15–30 seconds (as it is, then without point lights or with at most 2 an object, without lighting or textures, in a quarter of the pixels, without fog or clipping, without land, objects' triangles, or objects, and at half the view distance), and the console opens again with the times, plus the share of triangles clipped (and at the near or far plane, which should be none), the lights on each, and the GPU's own counters on a Wii, and a screenshot of the view goes to the log (see [testing.md](testing.md#measuring-a-slow-place)). Hands off the controls until it's done. `shot` (or F12 on a USB keyboard) saves a picture of the screen as a PNG in `guar/screenshots/` on the drive, in the background; `make sdlog` moves them into `shots/` (see [testing.md](testing.md#screenshots)). If drawing ever goes wrong and stays wrong, `memcheck` checks that the loaded data hasn't changed in memory and `gxreset` sets the GPU's start-up state again; both write to the log. `anim` says the play clock (what models that animate by themselves run by; it stops while the game is paused) and how many animated models were posed last frame, `assets` shows what the model and texture cache holds (also in the log), and `bench` measures the data drive's reads (a few seconds) and writes the results to the log.

### Music

The game's exploration music plays shuffled while Guar runs. It's converted separately from the pack (once is enough), and needs ffmpeg (`make doctor` says if it's there; if not, `sudo pacman -S ffmpeg`):

```sh
cd ~/Guar-Morrowind-Wii
python3 tools/converter/guarconv.py music build
make sddata SD=/run/media/$USER/WIIUSB
```

`music build` writes `converted/data/music` (48 KB per second of music, so roughly 120 MB for the soundtrack; a minute or two), and `make sddata` copies it with the pack. Console: `music` shows what's playing, `music next` skips; settings `music.volume` (0-100) and `music.enabled`.

### Model viewer

The second page of the test scene draws Morrowind models converted on your PC. Your game's files never go into the repository: you convert them yourself, into `converted/` (which git ignores), and copy them to the SD card or USB drive.

**Every model and cell in the game**, as one pack file (under 200 MB; a minute or two to build):

```sh
cd ~/Guar-Morrowind-Wii
python3 tools/converter/guarconv.py pack build
make sddata
```

`pack build` writes `converted/data/guar.pak` with every static model, the textures they use, and every cell's placed objects; `make sddata` copies `converted/data` to `guar/data` on the mounted SD card (add `SD=/run/media/$USER/WIIUSB` for a USB drive). When the pack is there, the viewer uses it and ignores loose files.

**A few models**, as loose files (handy for quick tests):

```sh
python3 tools/converter/guarconv.py mesh convert --out converted/data "o\\contain_barrel_01.nif"
make sddata
```

`mesh convert` takes several models at once, and each run adds to the list in `converted/data/models.txt`. To check a model on your PC first:

```sh
python3 tools/converter/guarconv.py mesh preview converted/data/meshes/o/contain_barrel_01.gmd converted/barrel.png
```

When there's a pack with cells, the game opens on a cell; otherwise, when there are models, on the viewer. **Start** (GameCube) or **+** steps through the pages.

| Input | GameCube | Wii Remote (+ Nunchuk) | Classic |
|---|---|---|---|
| Turn around the model | Control stick or C-stick | Point toward the screen edges, or the Nunchuk stick | Either stick |
| Closer / farther | D-pad up / down | D-pad up / down | D-pad up / down |
| Previous / next model | D-pad left / right | D-pad left / right | D-pad left / right |

Hold left or right to keep going. With a USB keyboard, `view` lists the models around the current one, `view 300` shows the 300th, and `view barrel` jumps to the next model whose name contains "barrel". `pack` shows what built the pack.

For now the viewer shows static models only: skinned meshes (bodies, creatures), particles, and animation aren't converted yet, and the light is a fixed sun.

### Troubleshooting

| Problem | Fix |
|---|---|
| `Password authentication is not supported` when cloning | Sign in with `gh auth login` (step 3) |
| `DEVKITPRO is not set` | Log out and back in, or `source /etc/profile.d/devkit-env.sh` |
| `error: target not found: wii-dev` | The devkitPro repositories aren't in `/etc/pacman.conf`, or you skipped `sudo pacman -Syu` (step 2) |
| `invalid or corrupted package (PGP signature)` | The devkitPro key isn't trusted yet (start of step 2) |
| `dolphin-emu: command not found` | `sudo pacman -S dolphin-emu`, or pass `DOLPHIN=...` (see above) |
| `make run` can't connect | The Homebrew Channel must be open on the Wii, and `WIILOAD` must hold the Wii's current IP; docs/testing.md ("Sending builds over Wi-Fi") has the checks |
| Dolphin says it can't boot `guar.dol` | Update to the latest code and `make clean && make`. Older builds made a file that current Dolphin rejects |
| Status shows `GameCube ports: -` in Dolphin | Dolphin thinks the controller is unplugged. In Controllers > Port 1 > Configure, set **Device** (top left) to your gamepad, or tick **Always Connected** under Options |
| Buttons don't respond in Dolphin | Click the Dolphin game window first; Dolphin ignores input while another window has focus |
| Dolphin seems frozen after switching windows | Check whether the CPU/GPU numbers at the bottom still change. If they do, the game is running and Dolphin has stopped passing input, a known Dolphin-on-Linux issue. Tick **Background Input** in Dolphin's Controllers window |
| No cursor in Dolphin | Move the mouse over the Dolphin window; check that Point is mapped in the Wii Remote settings |

## Using the converter

Requires Python 3.9 or newer, with no extra packages yet. Run these commands from the project folder (`cd ~/Guar-Morrowind-Wii` first).

**Where your game data is:** the converter finds Morrowind itself: Steam (including other library drives and the Flatpak version), GOG through Heroic, Lutris, or Wine, and the folder an OpenMW setup points to. The game has to be installed, but it doesn't need to have been run. Check what it found with `data find`; if it finds nothing, or the wrong copy, add `--data "/path/to/Morrowind/Data Files"` to any command.

**What goes into a build:** by default only the official content: Morrowind.esm, Tribunal.esm, and Bloodmoon.esm (whichever you have) and their BSAs. Mods are added on purpose, through a **profile** that names each extra file (see "Content policy" in [docs/roadmap.md](roadmap.md)). Building from a profile with mods asks for confirmation first.

```sh
# Where Morrowind is, and which files a build uses
python3 tools/converter/guarconv.py data find
python3 tools/converter/guarconv.py profile show

# A profile with mods: make one, edit it, use it with --profile
python3 tools/converter/guarconv.py profile new my-mods
python3 tools/converter/guarconv.py profile show my-mods
python3 tools/converter/guarconv.py profile list

# Archives and content files (these take file paths)
MW="$HOME/.local/share/Steam/steamapps/common/Morrowind/Data Files"
python3 tools/converter/guarconv.py bsa stats "$MW/Morrowind.bsa"
python3 tools/converter/guarconv.py bsa list  "$MW/Morrowind.bsa" --ext .nif
python3 tools/converter/guarconv.py esm info  "$MW/Morrowind.esm"
python3 tools/converter/guarconv.py esm check "$MW"/*.esm

# The merged load order: what each file adds, changes, and deletes
python3 tools/converter/guarconv.py plugins merge
python3 tools/converter/guarconv.py plugins merge --profile my-mods --out converted/merged.esp

# The Morrowind.ini values a build uses (weather, lighting, water, ...)
python3 tools/converter/guarconv.py ini
python3 tools/converter/guarconv.py ini Weather_Clear

# Which file or archive provides an asset
python3 tools/converter/guarconv.py data which "textures\\tx_rock_01.dds"

# Where a model appears in the game, with the OpenMW console command to go there
python3 tools/converter/guarconv.py data uses "x\\ex_common_trellis_withvine.nif"

# Textures: check that every texture converts, with totals
python3 tools/converter/guarconv.py texture check

# Convert one texture and preview the result as a PNG (pick a name from the list)
python3 tools/converter/guarconv.py bsa list "$MW/Morrowind.bsa" --ext .dds | head -20
python3 tools/converter/guarconv.py texture convert "textures\\NAME.dds" converted/test.gtx
python3 tools/converter/guarconv.py texture preview converted/test.gtx converted/test.png
xdg-open "$PWD/converted/test.png"

# Models: check that every model and animation reads and converts, with totals
python3 tools/converter/guarconv.py mesh check

# One model's scene graph and what the converter makes of each shape
python3 tools/converter/guarconv.py mesh info "o\\contain_barrel_01.nif"

# The pack the Wii reads: every model and its textures (see "Model viewer")
python3 tools/converter/guarconv.py pack build
python3 tools/converter/guarconv.py pack info converted/data/guar.pak
python3 tools/converter/guarconv.py pack list converted/data/guar.pak barrel

# What each cell costs the Wii (needs the pack): memory, draw calls, triangles
python3 tools/converter/guarconv.py budget
# ...and which models make up a place's triangles (an exterior's 3x3, or an interior by name)
python3 tools/converter/guarconv.py budget --cell -25 19 --top 25

# Convert models for the Wii (see "Model viewer"), and preview one as a PNG
python3 tools/converter/guarconv.py mesh convert --out converted/data "o\\contain_barrel_01.nif"
python3 tools/converter/guarconv.py mesh preview converted/data/meshes/o/contain_barrel_01.gmd converted/barrel.png
```

Profiles are plain text files in `~/.config/guar/profiles/` (`%APPDATA%\guar\profiles` on Windows), one line per extra file, in the style of OpenMW's `openmw.cfg`:

```
data="/home/me/mods/Some Mod"
fallback-archive=SomeMod.bsa
content=SomeMod.esp
```

`texture convert` reads straight from the game's archives (base game archives first, and loose files win, as in the game). The Wii's compact CMPR format (4 bits per texel) is used for:

- DXT1 textures, with no quality loss
- opaque DXT3/DXT5 textures, also with no quality loss
- cut-outs (leaves, fences, hair): textures that are solid or invisible apart from soft edges, which the game's alpha test makes hard anyway. A few texels change color slightly.

Only textures with smooth transparency use the larger RGB5A3.

Anything larger than 512×512 is reduced using its own smaller mipmaps (`--max-size` changes the limit). The preview PNG shows exactly what the Wii will display. `converted/` is gitignored. The file format is described in [docs/formats.md](formats.md).

`mesh check` reads every model (`tools/converter/nif.py`, ported from OpenMW's NIF code) and also converts each one in memory, reporting sizes and what was left out. `mesh convert` flattens a model's node tree, merges shapes that share a material, and writes one display list per material (`tools/converter/mesh.py`); the textures it uses are converted alongside. The `.gmd` format is in [docs/formats.md](formats.md).

`plugins merge` reports what each file adds, changes, and deletes, and lists records that several plugins change (where load order matters). `--out` writes the merged result as one `.esp` for checking in OpenMW-CS. Listing files after `merge` uses exactly those, in that order, for testing.

### Scripts

`guarconv scripts check` compiles every script in the load order with OpenMW's own compiler, as OpenMW does the first time each runs, and lists the ones that fail; `--warnings` also lists those OpenMW compiles with warnings, and naming scripts (`guarconv scripts check fargothscript`) shows their compiler output, size and local variables. `pack build` compiles them into the pack too, and the Wii runs them (the objects' scripts in the cells around you, and the global ones), and the console runs one with `script <id>` and shows or sets a global with `global <name> [value]`. It needs `scriptc`, the compiler as a program: `make scriptc` builds it (`tools/scriptc/`, with g++ or clang that know C++20; on CachyOS, `sudo pacman -S gcc`); `python3 tools/scriptc/build.py` does the same without `make` (CI uses it on Windows and macOS, and the release's setup programs carry the `--portable` build inside them).

## Tests and formatting

```sh
make test          # converter tests + PC-side engine tests (no devkitPro needed)
make scriptc       # the converter's script compiler (OpenMW's; any C++20 compiler)
make format        # format C and Python code with pinned tool versions
make format-check  # what CI runs
```

GitHub Actions runs these and builds `guar.dol` on every push. The Homebrew Channel package is attached to each run as an artifact.

