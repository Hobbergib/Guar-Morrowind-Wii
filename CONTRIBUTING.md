# Contributing to Guar

Thanks for helping. This project is meant to be read and maintained by people, so clear code matters more than clever code. This page covers how to build, how the code is organized, and the conventions to follow.

## Getting set up

Follow **Setup** in [docs/development.md](docs/development.md), then run:

```sh
make doctor      # checks your tools
make             # builds guar.dol
make test        # converter tests and PC-side engine tests
make format      # formats C and Python code (installs pinned tools into .tools/ the first time)
```

CI runs `make`, `make test`, and `make format-check` on every push and pull request.

## Principles

These come from [docs/architecture.md](docs/architecture.md). Read its "Guiding rules" before larger changes.

- **Bare minimum first.** Get something working end to end in its simplest form, then improve it. Work in [roadmap](docs/roadmap.md) order; new ideas go in its parking lot.
- **Measure, then optimize.** Reach for a technique from [optimizations.md](docs/optimizations.md) when a measurement calls for it; only its "Day one" rules apply from the start.
- **Frame rate over looks.** A steady frame rate comes first. If a change costs frame time, say how much and in what scene.
- **Do the hard work offline.** If something can be computed on a PC, it belongs in the converter, not the engine.
- **Plain code.** Write the obvious version. Comments explain *why*, not *what*.

## Layout

| Path | What lives there |
|---|---|
| `source/<module>/`, `include/<module>/` | Engine code (C, runs on the Wii). Each `.c` file has a matching header. |
| `tests/host/` | Tests for engine code that doesn't touch libogc. They run on a PC. |
| `tools/converter/` | The PC-side converter (Python), with tests in `tests/`. |
| `docs/` | Design notes: `soul.md` (intent), `roadmap.md` (phases), `architecture.md` (current design), `optimizations.md` (techniques), `status.md` (progress). Update `architecture.md` when the design changes and `status.md` when anything is done or measured. |

C file names must be unique across all folders, because the build puts every object file in one directory.

## C conventions (engine)

- **Language:** C11 (`-std=gnu11`) with devkitPPC and libogc. It must build with no warnings under `-Wall -Wextra`.
- **Naming:**
  - Functions are `module_verb_noun()`, for example `input_update()` and `arena_alloc()`.
  - Types are `PascalCase` (`SwingDetector`).
  - Macros and enum values are `UPPER_CASE`.
  - File-level static variables start with `s_`, and constant tables with `k_`.
- **Memory:** no `malloc` during gameplay. Allocate long-lived things at startup, and anything streamed from arenas (`core/arena.h`). Align anything the GPU reads to 32 bytes.
- **State:** each module keeps its state in `static` variables in its own `.c` file and exposes functions. No global variables in headers.
- **Keep libogc out of logic.** Code that is pure math or decisions, like the swing detector, shouldn't include libogc headers, so it can be tested in `tests/host/`.
- **Magic numbers:** tuning values get a named `#define` with a comment giving their unit (g, frames, pixels).
- **Formatting:** `make format` (clang-format; the settings are in `.clang-format`). If a table reads better as aligned columns, wrap it in `/* clang-format off */` and `/* clang-format on */`.

## Python conventions (converter)

- Python 3.9+ and the standard library only, so the converter runs anywhere without installing anything.
- Use type hints and dataclasses. Raise a module-specific exception (`EsmError`, `BsaError`) for bad input, with the file name in the message.
- Every file format reader gets tests in `tools/converter/tests/`. Build the test data in the test itself; never commit game files.
- **Formatting and lint:** `make format` (ruff; the settings are in `pyproject.toml`).

## Game data and licensing

- **Never commit Bethesda files** (`.esm`, `.esp`, `.bsa`, `.nif`, `.dds` from the game), or anything converted from them. Test with your own copy of the game. `gamedata/` is gitignored for that purpose.
- Public-domain test assets (for example OpenMW's CC0 example suite) are fine, with their license noted.
- The project is **GPL-3.0-only**, like [OpenMW](https://gitlab.com/OpenMW/openmw), so OpenMW code may be adapted here. When you do, add a comment naming the OpenMW file and commit it came from, so its history can be traced. Remember that OpenMW targets modern PCs: its *file-format knowledge and game rules* transfer well, but its runtime designs often assume multiple cores, programmable shaders, and gigabytes of RAM that the Wii doesn't have.

## Making a change

1. Keep pull requests small and about one thing.
2. Add or update tests for logic you change.
3. Run `make format`, `make test`, and `make`. Test in Dolphin when the change affects what's on screen or input.
4. Explain in the pull request what you tested, and on what (Dolphin, hardware, which controller).
