# Notes for AI assistants

Read these before making design decisions:

1. [docs/soul.md](docs/soul.md): what this project is, why it's built this way, and its working agreements. When code and that file disagree, ask the maintainer rather than guess.
2. [docs/status.md](docs/status.md): what's done, measured, and different from the plans right now.
3. [docs/roadmap.md](docs/roadmap.md): the build order (phases), content policy, and "OpenMW behavior, not vanilla".
4. [docs/architecture.md](docs/architecture.md): the current design and performance rules.
5. [docs/optimizations.md](docs/optimizations.md): techniques to use when measurements call for them (plus the "Day one" rules).
6. [CONTRIBUTING.md](CONTRIBUTING.md): code conventions.

## Working agreements (from soul.md)

- Do what's already established and works: follow OpenMW, for behavior and mechanics and for how systems are built (port its algorithms and numbers), preferring OpenMW over the original game. Deviate only for Wii-specific reasons, and record them in status.md.

- Verify every libogc/GX function, struct field, and enum against the headers in `$DEVKITPRO/libogc/include` (and the libogc sources) before using it. Don't guess.
- Test automatically first: `make test` (PC) and `make autotest` (scripted runs of the game in Dolphin, tests/game/). Add a test or a script for each fix and feature. Batch the maintainer's Wii testing for significant progress, and for what only the Wii shows (speed, memory, feel).
- You can't see the screen. Ask the maintainer to describe or screenshot rendering results, and to test on real hardware (in batches), which reveals memory and timing problems Dolphin hides.
- Say which arena or memory pool any new system lives in. No streamed allocations on the general heap.
- If work can move into the converter, it goes there.
- Keep modules small and focused. Every `.c` file needs a unique name, because object files share one build folder.
- Put testing and verification requests in one consolidated list at the end of a response.
- Be honest about difficulty and scope.
- Work in roadmap order; new ideas go in the roadmap's parking lot, not into the current phase.
- At the end of a session that changes anything, update docs/status.md (done, measured, deviations, open questions).
- Never commit game data.
- Keep session links private: no "Claude-Session:" lines or claude.ai session URLs in commit messages or pull request descriptions (the maintainer's request).

## Commands

```sh
make doctor        # check the toolchain
make               # build guar.dol (needs devkitPro: DEVKITPRO, DEVKITPPC)
make test          # converter tests + host-side engine tests (no devkitPro needed)
make physref       # OpenMW's own movement code beside Guar's (needs Bullet + OpenSceneGraph; in make test)
make airef         # OpenMW's own AI beside Guar's (needs OpenSceneGraph; in make test)
make dialref       # OpenMW's own dialogue beside Guar's (needs make scriptc; in make test)
make itemref       # OpenMW's own items and inventories beside Guar's (in make test)
make autotest      # scripted runs in headless Dolphin (DOLPHIN_NOGUI=...; docs/testing.md)
make format        # clang-format + ruff with pinned versions (CI runs make format-check)
python3 tools/gamedata.py fetch   # the maintainer's own game files (private repo; cloud sessions; docs/testing.md)
make dolphin       # build and run in Dolphin
```

The maintainer works on CachyOS (Arch) with bash and is new to git and GitHub. Give complete copy-pasteable commands that start with `cd ~/Guar-Morrowind-Wii`. For manual testing, point to [docs/testing.md](docs/testing.md). Whenever a test asks them to go somewhere in the game, give the exact console command for it (`coe x y` or `coc "name"`); docs/testing.md lists the usual places.
