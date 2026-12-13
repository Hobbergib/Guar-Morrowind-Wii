# Playing Guar on your Wii

Guar runs Morrowind on a Wii, using your own copy of the game. It's an early test version: you can walk around the world, go through doors, and listen to the music, but there are no people, quests, inventory or saving yet.

## What you need

- A Wii with the **Homebrew Channel**. If yours doesn't have it, <https://wii.hacks.guide> shows how to install it.
- An **SD card or USB drive formatted as FAT32**, with about 1 GB free. Most SD cards up to 32 GB come formatted that way.
- **Morrowind** installed on your computer (Steam, GOG, a disc, or OpenMW's setup all work). Guar uses its files; none come with Guar.
- **ffmpeg**, if you want music (optional, see below).

## Setting it up

1. Download the zip for your computer from Guar's releases page and unzip it anywhere.
2. Put the SD card or USB drive in your computer. On Linux, open it in the file manager once, so it's mounted.
3. Start **guar-setup** from the unzipped folder:
   - **Windows:** double-click `guar-setup.exe`. If Windows says it protected your PC, choose *More info*, then *Run anyway* (Guar isn't signed).
   - **macOS:** double-click `guar-setup`. If macOS says it can't check it for malware (Guar isn't signed), open *System Settings*, *Privacy & Security*, choose *Open Anyway* near the bottom, and double-click it again.
   - **Linux:** in a terminal, in the unzipped folder: `./guar-setup`
4. It finds Morrowind and asks whether to use two recommended mods that make the game's models lighter for the Wii (the Morrowind Optimization Patch and Project Atlas). Press Enter for yes: it downloads them once (about 160 MB) and keeps them for next time. Say n to use the game alone.
5. It lists your SD cards and USB drives. Pick one and say yes. It takes a minute or two (longer with music).
6. Eject the card or drive safely, put it in the Wii, open the Homebrew Channel, and choose **Guar**.

To update Guar later, download the new zip and run its guar-setup the same way. It replaces Guar's files on the card and keeps your settings.

## Music

guar-setup converts the game's music with **ffmpeg**, if it's installed:

| Your computer | Install ffmpeg with |
|---|---|
| Arch, CachyOS, Manjaro, EndeavourOS | `sudo pacman -S ffmpeg` |
| Debian, Ubuntu, Linux Mint, Pop!_OS | `sudo apt install ffmpeg` |
| Fedora | `sudo dnf install ffmpeg-free` |
| macOS (with Homebrew) | `brew install ffmpeg` |
| Windows | `winget install ffmpeg` (then open a new window) |

Then run guar-setup again.

## Controls

| | GameCube | Wii Remote + Nunchuk | Classic Controller |
|---|---|---|---|
| Walk | Control stick | Nunchuk stick | Left stick |
| Look | C-stick | Point toward the edges of the screen | Right stick |
| Use (doors) | A | A | A |
| Jump | Y | C | X |
| Exit to the Homebrew Channel | Start + Z | HOME | HOME |

## If something goes wrong

- **"Couldn't find Morrowind"**: type or paste the path of Morrowind's folder when it asks (the one with `Data Files` in it).
- **"No SD card or USB drive found"**: check it's plugged in and, on Linux, open it in the file manager first. Or run guar-setup with `--drive` and the drive's folder.
- **"Not FAT32"**: the Wii can't read it. Copy off anything you want to keep, then format it as FAT32 (Windows: right-click the drive, *Format*; macOS: Disk Utility, *MS-DOS (FAT)*; Linux: GNOME Disks or KDE Partition Manager).
- **"The recommended mods didn't download"**: guar-setup goes on with the game alone. Check your internet connection and run it again; it picks up where the download stopped. If a build with them ever fails, it builds the game alone too, so Guar still installs.
- **Guar doesn't appear in the Homebrew Channel**: check the card has an `apps/guar` folder with `boot.dol` in it.
- **Something else**: Guar writes a log on the card, in `guar/logs/guar.log`. Include it when you report a problem.
