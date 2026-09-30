# Notes for AI assistants

Read these before making design decisions:

1. [docs/soul.md](docs/soul.md): what this project is, why it's built this way, and its working agreements. When code and that file disagree, ask the maintainer rather than guess.
2. [docs/architecture.md](docs/architecture.md): the current design, performance rules, and roadmap.
3. [CONTRIBUTING.md](CONTRIBUTING.md): code conventions.

## Working agreements (from soul.md)

- Verify every libogc/GX function, struct field, and enum against the headers in `$DEVKITPRO/libogc/include` (and the libogc sources) before using it. Don't guess.
- You can't see the screen. Ask the maintainer to describe or screenshot rendering results, and to test on real hardware, which reveals memory and timing problems Dolphin hides.
- Say which arena or memory pool any new system lives in. No streamed allocations on the general heap.
- If work can move into the converter, it goes there.
- Keep modules small and focused. Every `.c` file needs a unique name, because object files share one build folder.
- Put testing and verification requests in one consolidated list at the end of a response.
- Be honest about difficulty and scope.
- Never commit game data.

## Commands

```sh
make doctor        # check the toolchain
make               # build guar.dol (needs devkitPro: DEVKITPRO, DEVKITPPC)
make test          # converter tests + host-side engine tests (no devkitPro needed)
make format        # clang-format + ruff with pinned versions (CI runs make format-check)
make dolphin       # build and run in Dolphin
```

The maintainer works on CachyOS (Arch) with bash and is new to git and GitHub. Give complete copy-pasteable commands that start with `cd ~/Morrowind-Wii`. For manual testing, point to [docs/testing.md](docs/testing.md).
