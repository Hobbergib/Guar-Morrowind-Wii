# OpenMW's script compiler and interpreter

From [OpenMW](https://gitlab.com/OpenMW/openmw) at commit
`d48d4f0e705354661d6817fe54ec8f9e583f34ec` (2026-12-12), under the GNU
GPL version 3 (OpenMW's license, the same as Guar's).

Copied unchanged, in OpenMW's own layout so they can be compared with new
OpenMW versions file by file:

- `components/compiler/`: MWScript's compiler (all of it).
- `components/interpreter/`: its interpreter (the sources; not its docs).
- `components/misc/messageformatparser.*`, `components/misc/strings/lower.hpp`,
  `algorithm.hpp`, `conversion.hpp`: what those two use from OpenMW's misc.

Guar's own stand-ins for two OpenMW headers they include, with only what
they use:

- `components/esm/refid.hpp`: `ESM::RefId`, a record ID from a string,
  compared without regard to case.
- `components/debug/debuglog.hpp`: `Log(level) << ...`, sent to
  `Debug::logSink`, which the program sets.

OpenMW's tests for these (`apps/openmw_tests/mwscript/`) are in
`tests/host/openmw/`, also unchanged, run by `make test` on a small stand-in
for GoogleTest.

Used by `tools/scriptc` (the converter's script compiler, on the PC); the Wii
will build the same files for its console (roadmap, Phase 7).

## OpenMW's movement code

Also from that commit, unchanged: `apps/openmw/mwphysics/` `movementsolver`,
`stepper`, `trace`, `actorconvexcallback`, `contacttestwrapper`,
`constants.hpp` and `collisiontype.hpp`, and `components/misc/constants.hpp`:
how OpenMW moves an actor (on Bullet). Guar's stand-ins, with only what those
use: `mwphysics/` `physicssystem.hpp` (the frame data, its fields not const),
`actor.hpp`, `object.hpp`, `ptrholder.hpp`, `projectile.hpp`,
`projectileconvexcallback.hpp`; `mwworld/esmstore.hpp`,
`mwbase/environment.hpp`, `components/esm3/loadgmst.hpp` (game settings, for
storms, never looked up), and `components/misc/convert.hpp` (OpenSceneGraph
to Bullet vectors).

Also unchanged from that commit: `components/bullethelpers/heightfield.hpp`
(where a cell's land sits). Physref builds the land the way
`apps/openmw/mwphysics/heightfield.cpp` does (Bullet's heightfield, split in
a checkerboard), with that file's few lines in physref.cpp, since the file
itself needs OpenMW's physics thread and land store.

Used by `tools/physref`, which moves OpenMW's actor and Guar's
(`source/physics/mover.c`) the same way through the same shapes and compares
them step by step (`make test`, on a PC with a double-precision Bullet and
OpenSceneGraph; see its Makefile).

## OpenMW's actors

From a later commit, `bbd200cd83667aa208e12612124e13646194e907`
(2026-12-20), unchanged: `apps/openmw/mwmechanics/` `aisequence`, `aiwander`,
`aitravel`, `aifollow`, `aiescort`, `aiactivate`, `aiavoiddoor`, `aipackage`,
`pathfinding`, `pathgrid`, `obstacle` and `steering` (how an actor goes from
one thing it has to do to the next, does each, finds its way and steps round
things), with the headers `aitimer`, `aistate`, `aistatefwd`,
`aitemporarybase`, `typedaipackage`, `aipackagetypeid`, `movement` and
`greetingstate`; `mwworld/movementdirection.hpp`; `components/misc/` `rng`,
`timer.hpp`, `coordinateconverter.hpp` and `pathgridutils.hpp`; and
`components/detournavigator/` `flags.hpp` and `status.hpp`. And of
`actors.cpp` two functions, unchanged, in a file of their own
(`actors_greeting.cpp`: how actors greet the player). What else they
include is stood in for by `tools/airef/openmw_world.hpp` (a flat world of
points, walls, doors and other actors, and no navigation mesh) and
`openmw_combat.hpp` (AiCombat, AiPursue and the like, which `aisequence`
names and nothing here starts).

Used by `tools/airef`, which gives OpenMW's actor and Guar's (`source/ai/`)
the same things to do in the same places with the same random numbers, and
compares them step by step (`make test`, on a PC with OpenSceneGraph).

## OpenMW's dialogue

From the same commit as the actors, unchanged: `apps/openmw/mwdialogue/`
`filter`, `selectwrapper` and `keywordsearch` (which line someone says, and
the topics a text names), and `components/esm3/` `dialoguecondition`,
`loadinfo`, `loaddial.hpp` and `infoorder.hpp` (how a line and what it asks
for are read). And of `mechanicsmanagerimp.cpp` three functions, unchanged,
in a file of their own (`mwmechanics/mechanicsmanager_disposition.cpp`: how
much someone likes the player, and persuading them). And
`apps/openmw/mwgui/journalviewmodel` with `components/misc/utf8stream.hpp`:
what the journal's window shows.

Whole talks are run by its `dialoguemanagerimp`, `journalimp`, `quest`,
`topic` and `journalentry`, with the interfaces the rest of OpenMW sees them
by (`mwbase/dialoguemanager.hpp`, `journal.hpp`) and the dialogue's script
functions (`mwscript/dialogueextensions.cpp`), all unchanged, and by the
compiler and the interpreter above. What else they include is stood in for by
`tools/dialref/openmw_world.hpp` (a speaker, a player and what lines ask
about).

Used by `tools/dialref`, which asks OpenMW's filter and Guar's
(`source/game/`) what someone says about every topic, over the same game and
moments in it, and has both hold the same talks (`make test`).

## What people have in OpenMW

From the same commit as the actors, unchanged:
`apps/openmw/mwworld/containerstore` and `ptr.hpp`,
`apps/openmw/mwmechanics/` `levelledlist` and `inventory.hpp`,
`apps/openmw/mwscript/containerextensions` and
`components/misc/strings/format.hpp`: what someone starts with, what comes of
a random list, and scripts' AddItem, RemoveItem and GetItemCount. What else
they include is stood in for by `tools/itemref/openmw_world.hpp` (records, and
people, creatures and containers placed in one room).

Used by `tools/itemref`, which runs the same little scripts over the same
people and containers on both sides (Guar's: `source/world/itemstore.c`,
`source/game/itemfile.c`, `source/script/scriptitems.c`) and compares what's
counted, said and left with everyone (`make test`).

To update: copy those files again from a newer OpenMW, run `make test`, and
record the commit here (each section's own).
