# Host-side unit tests for engine code that doesn't depend on libogc.
# Runs on a PC with any C compiler:  make -C tests/host
CC      ?= cc
CXX     ?= c++
CFLAGS  := -std=gnu11 -O1 -g -Wall -Wextra -Werror -iquote ../../include
ROOT    := ../..
# For what reads files that could be damaged.
MEMCHECK := -fsanitize=address,undefined -fno-sanitize-recover=all
OUT     := build

TESTS   := test_swing test_pointer test_framepace test_framegraph test_pngwrite test_yuvrows test_console test_log test_pack test_ima test_checksum test_blockalloc test_worldstate test_mover test_landgrid test_movement test_headbob test_coltree test_eyepoint test_fontlayout test_focus test_mwscript test_scriptvm test_scriptlocals test_globalscripts test_scriptnames test_gametime test_consolecompile test_padkeys test_farrefs test_msgbox test_skinpose test_animkeys test_fixedstep test_hitch test_scriptstage test_nearest test_normalmtx test_fpu test_animset test_character test_dice test_pathgrid test_wander test_sequence test_orders test_away test_gmst test_relations test_talklog test_journal test_farparts test_bookpages test_itemstore

# The PC's own Bullet with double precision, when it's installed (Debian and
# Ubuntu: libbullet-dev): Guar's use of Bullet's code is compared with it.
ifneq ($(wildcard /usr/lib/*/libBulletCollision-float64.so),)
TESTS += test_bulletcast
endif

.PHONY: all clean
all: $(addprefix $(OUT)/,$(TESTS))
	@for t in $^; do echo "== $$t"; ./$$t || exit 1; done

$(OUT)/test_swing: test_swing.c $(ROOT)/source/input/swing.c $(ROOT)/include/input/swing.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_swing.c $(ROOT)/source/input/swing.c -lm

$(OUT)/test_pointer: test_pointer.c $(ROOT)/source/input/pointer.c $(ROOT)/include/input/pointer.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_pointer.c $(ROOT)/source/input/pointer.c -lm

$(OUT)/test_framepace: test_framepace.c $(ROOT)/source/core/framepace.c $(ROOT)/include/core/framepace.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_framepace.c $(ROOT)/source/core/framepace.c

$(OUT)/test_framegraph: test_framegraph.c $(ROOT)/source/core/framegraph.c $(ROOT)/include/core/framegraph.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_framegraph.c $(ROOT)/source/core/framegraph.c -lm

$(OUT)/test_pngwrite: test_pngwrite.c $(ROOT)/source/core/pngwrite.c $(ROOT)/include/core/pngwrite.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_pngwrite.c $(ROOT)/source/core/pngwrite.c -lz

$(OUT)/test_yuvrows: test_yuvrows.c $(ROOT)/source/core/yuvrows.c $(ROOT)/include/core/yuvrows.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_yuvrows.c $(ROOT)/source/core/yuvrows.c

$(OUT)/test_console: test_console.c $(ROOT)/source/core/console.c $(ROOT)/source/core/settings.c \
		$(ROOT)/source/core/log.c $(ROOT)/include/core/console.h $(ROOT)/include/core/settings.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_console.c $(ROOT)/source/core/console.c $(ROOT)/source/core/settings.c \
		$(ROOT)/source/core/log.c -lm

$(OUT)/test_scriptstage: test_scriptstage.c $(ROOT)/source/script/scriptstage.c \
		$(ROOT)/include/script/scriptstage.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_scriptstage.c $(ROOT)/source/script/scriptstage.c

$(OUT)/test_nearest: test_nearest.c $(ROOT)/source/scene/nearest.c $(ROOT)/include/scene/nearest.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_nearest.c $(ROOT)/source/scene/nearest.c

$(OUT)/test_normalmtx: test_normalmtx.c $(ROOT)/source/scene/normalmtx.c \
		$(ROOT)/include/scene/normalmtx.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_normalmtx.c $(ROOT)/source/scene/normalmtx.c -lm

$(OUT)/test_hitch: test_hitch.c $(ROOT)/source/core/hitch.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c $(ROOT)/source/core/log.c $(ROOT)/include/core/hitch.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_hitch.c $(ROOT)/source/core/hitch.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c $(ROOT)/source/core/log.c -lm

$(OUT)/test_log: test_log.c $(ROOT)/source/core/log.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c $(ROOT)/include/core/log.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_log.c $(ROOT)/source/core/log.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c -lm

$(OUT)/test_pack: test_pack.c $(ROOT)/source/core/pack.c $(ROOT)/include/core/pack.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_pack.c $(ROOT)/source/core/pack.c

clean:
	rm -rf $(OUT)

$(OUT)/test_ima: test_ima.c ima_vectors.h $(ROOT)/source/audio/ima.c $(ROOT)/include/audio/ima.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_ima.c $(ROOT)/source/audio/ima.c

$(OUT)/test_checksum: test_checksum.c $(ROOT)/source/core/checksum.c $(ROOT)/include/core/checksum.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_checksum.c $(ROOT)/source/core/checksum.c

$(OUT)/test_blockalloc: test_blockalloc.c $(ROOT)/source/core/blockalloc.c $(ROOT)/include/core/blockalloc.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_blockalloc.c $(ROOT)/source/core/blockalloc.c

$(OUT)/test_worldstate: test_worldstate.c $(ROOT)/source/world/worldstate.c $(ROOT)/include/world/worldstate.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_worldstate.c $(ROOT)/source/world/worldstate.c

# Bullet's contact code (third_party/bullet), as the Wii builds it.
BULLET     := $(ROOT)/third_party/bullet
BULLETCAST := $(OUT)/bulletcast.o
$(BULLETCAST): $(ROOT)/source/physics/bulletcast.cpp $(ROOT)/include/physics/bulletcast.h \
		$(ROOT)/include/physics/sweep.h $(shell find $(BULLET) -name '*.h' -o -name '*.cpp')
	@mkdir -p $(OUT)
	$(CXX) -std=c++20 -O2 -Wall -Wextra -Werror -iquote ../../include -isystem $(BULLET) -c -o $@ $<

MOVER := $(addprefix $(ROOT)/source/physics/,sweep.c mover.c actorsweep.c ray.c)
$(OUT)/test_mover: test_mover.c $(MOVER) $(ROOT)/include/core/fpu.h $(ROOT)/include/physics/sweep.h \
		$(ROOT)/include/physics/mover.h $(ROOT)/include/physics/actorsweep.h \
		$(ROOT)/include/physics/ray.h $(BULLETCAST)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_mover.c $(MOVER) $(BULLETCAST) -lm -lstdc++ -Wl,--wrap=bullet_cast

# The same code beside the PC's own Bullet, bit for bit.
$(OUT)/test_bulletcast: test_bulletcast.cpp $(BULLETCAST)
	@mkdir -p $(OUT)
	$(CXX) -std=c++20 -O2 -w -DBT_USE_DOUBLE_PRECISION -isystem /usr/include/bullet \
		-iquote ../../include -o $@ test_bulletcast.cpp $(BULLETCAST) \
		-lBulletCollision-float64 -lLinearMath-float64

$(OUT)/test_landgrid: test_landgrid.c $(ROOT)/source/physics/landgrid.c $(ROOT)/include/physics/landgrid.h \
		$(ROOT)/include/physics/sweep.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_landgrid.c $(ROOT)/source/physics/landgrid.c -lm

$(OUT)/test_fixedstep: test_fixedstep.c $(ROOT)/source/physics/fixedstep.c $(ROOT)/include/physics/fixedstep.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_fixedstep.c $(ROOT)/source/physics/fixedstep.c -lm

$(OUT)/test_movement: test_movement.c $(ROOT)/source/physics/movement.c \
		$(ROOT)/include/physics/movement.h $(ROOT)/include/physics/mover.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_movement.c $(ROOT)/source/physics/movement.c -lm

$(OUT)/test_headbob: test_headbob.c $(ROOT)/source/scene/headbob.c $(ROOT)/include/scene/headbob.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_headbob.c $(ROOT)/source/scene/headbob.c -lm

$(OUT)/test_eyepoint: test_eyepoint.c $(ROOT)/source/scene/eyepoint.c $(ROOT)/include/scene/eyepoint.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_eyepoint.c $(ROOT)/source/scene/eyepoint.c -lm

COLTREE := $(addprefix $(ROOT)/source/physics/,coltree.c boxtree.c ray.c)
$(OUT)/test_coltree: test_coltree.c $(COLTREE) $(ROOT)/include/core/fpu.h \
		$(ROOT)/include/physics/coltree.h $(ROOT)/include/physics/boxtree.h \
		$(ROOT)/include/physics/ray.h $(ROOT)/include/physics/sweep.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_coltree.c $(COLTREE) -lm

# Optimized: it goes through every float.
$(OUT)/test_fpu: test_fpu.c $(ROOT)/include/core/fpu.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -O2 -o $@ test_fpu.c -lm

ANIMSET := $(addprefix $(ROOT)/source/scene/,animset.c animplay.c)
$(OUT)/test_animset: test_animset.c setmaker.h $(ANIMSET) $(ROOT)/include/scene/animset.h \
		$(ROOT)/include/scene/animplay.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_animset.c $(ANIMSET) -lm

$(OUT)/test_character: test_character.c setmaker.h $(ANIMSET) $(ROOT)/source/scene/character.c \
		$(ROOT)/include/scene/character.h $(ROOT)/include/scene/animset.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_character.c $(ROOT)/source/scene/character.c $(ANIMSET) -lm

$(OUT)/test_dice: test_dice.c $(ROOT)/source/core/dice.c $(ROOT)/include/core/dice.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_dice.c $(ROOT)/source/core/dice.c -lm

$(OUT)/test_pathgrid: test_pathgrid.c gridmaker.h $(ROOT)/source/ai/pathgrid.c $(ROOT)/include/ai/pathgrid.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_pathgrid.c $(ROOT)/source/ai/pathgrid.c -lm

AI := $(addprefix $(ROOT)/source/,ai/sequence.c ai/greeting.c ai/wander.c ai/travel.c ai/follow.c \
	ai/pathwalk.c ai/pathgrid.c core/dice.c)
$(OUT)/test_wander: test_wander.c gridmaker.h $(AI) $(wildcard $(ROOT)/include/ai/*.h)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_wander.c $(AI) -lm

$(OUT)/test_orders: test_orders.c $(ROOT)/source/world/orders.c $(ROOT)/include/world/orders.h \
		$(ROOT)/include/ai/package.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_orders.c $(ROOT)/source/world/orders.c

$(OUT)/test_away: test_away.c $(ROOT)/source/world/away.c $(ROOT)/include/world/away.h \
		$(ROOT)/include/world/worldstate.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_away.c $(ROOT)/source/world/away.c

$(OUT)/test_farparts: test_farparts.c check.h $(ROOT)/source/world/farparts.c $(ROOT)/source/world/away.c \
		$(ROOT)/include/world/farparts.h $(ROOT)/include/world/away.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(MEMCHECK) -o $@ test_farparts.c $(ROOT)/source/world/farparts.c \
		$(ROOT)/source/world/away.c

$(OUT)/test_sequence: test_sequence.c $(AI) $(wildcard $(ROOT)/include/ai/*.h)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_sequence.c $(AI) -lm

$(OUT)/test_fontlayout: test_fontlayout.c $(ROOT)/source/gfx/fontlayout.c $(ROOT)/include/gfx/fontlayout.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_fontlayout.c $(ROOT)/source/gfx/fontlayout.c -lm

$(OUT)/test_padkeys: test_padkeys.c $(ROOT)/source/ui/padkeys.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c $(ROOT)/source/core/log.c $(ROOT)/include/ui/padkeys.h \
		$(ROOT)/include/core/console.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_padkeys.c $(ROOT)/source/ui/padkeys.c $(ROOT)/source/core/console.c \
		$(ROOT)/source/core/settings.c $(ROOT)/source/core/log.c -lm

$(OUT)/test_farrefs: test_farrefs.c $(ROOT)/source/script/farrefs.c $(ROOT)/source/script/scriptlocals.c \
		$(ROOT)/source/world/worldstate.c $(ROOT)/source/world/away.c $(ROOT)/include/script/farrefs.h \
		$(ROOT)/include/world/away.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_farrefs.c $(ROOT)/source/script/farrefs.c \
		$(ROOT)/source/script/scriptlocals.c $(ROOT)/source/world/worldstate.c $(ROOT)/source/world/away.c

$(OUT)/test_msgbox: test_msgbox.c $(ROOT)/source/ui/msgbox.c $(ROOT)/source/core/log.c \
		$(ROOT)/source/core/console.c $(ROOT)/source/core/settings.c $(ROOT)/include/ui/msgbox.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_msgbox.c $(ROOT)/source/ui/msgbox.c $(ROOT)/source/core/log.c \
		$(ROOT)/source/core/console.c $(ROOT)/source/core/settings.c -lm

$(OUT)/test_skinpose: test_skinpose.c $(ROOT)/source/scene/skinpose.c $(ROOT)/include/scene/skinpose.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_skinpose.c $(ROOT)/source/scene/skinpose.c -lm

$(OUT)/test_animkeys: test_animkeys.c $(ROOT)/source/scene/animkeys.c $(ROOT)/include/scene/animkeys.h \
		$(ROOT)/include/scene/skinpose.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_animkeys.c $(ROOT)/source/scene/animkeys.c -lm

$(OUT)/test_focus: test_focus.c $(ROOT)/source/ui/focus.c $(ROOT)/include/ui/focus.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_focus.c $(ROOT)/source/ui/focus.c -lm

# OpenMW's script compiler and interpreter (third_party/openmw), with OpenMW's
# own MWScript tests (openmw/testscripts.cpp) on a small stand-in for gtest.
OPENMW     := $(ROOT)/third_party/openmw
OPENMW_SRC := $(wildcard $(OPENMW)/components/compiler/*.cpp) \
              $(wildcard $(OPENMW)/components/interpreter/*.cpp) \
              $(OPENMW)/components/misc/messageformatparser.cpp
$(OUT)/test_mwscript: openmw/main.cpp openmw/testscripts.cpp openmw/testutils.hpp openmw/gtest/gtest.h \
		$(OPENMW_SRC) $(wildcard $(OPENMW)/components/*/*.hpp)
	@mkdir -p $(OUT)
	$(CXX) -std=c++20 -O1 -g -w -I openmw -I $(OPENMW) -o $@ openmw/main.cpp openmw/testscripts.cpp $(OPENMW_SRC)

# The C interpreter (source/script) against OpenMW's, on scripts OpenMW's
# compiler makes.
SCRIPTVM_C := $(ROOT)/source/script/scriptvm.c $(ROOT)/source/script/scriptfmt.c
$(OUT)/scriptvm_c.o: $(SCRIPTVM_C) $(ROOT)/include/script/scriptvm.h $(ROOT)/include/script/scriptfmt.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $(OUT)/scriptvm.o $(ROOT)/source/script/scriptvm.c
	$(CC) $(CFLAGS) -c -o $(OUT)/scriptfmt.o $(ROOT)/source/script/scriptfmt.c
	touch $@
$(OUT)/test_scriptvm: test_scriptvm.cpp $(OUT)/scriptvm_c.o $(OPENMW_SRC) $(wildcard $(OPENMW)/components/*/*.hpp)
	$(CXX) -std=c++20 -O1 -g -w -iquote ../../include -I $(OPENMW) -o $@ test_scriptvm.cpp \
		$(OUT)/scriptvm.o $(OUT)/scriptfmt.o $(OPENMW_SRC)

$(OUT)/test_scriptlocals: test_scriptlocals.c $(ROOT)/source/script/scriptlocals.c $(ROOT)/include/script/scriptlocals.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_scriptlocals.c $(ROOT)/source/script/scriptlocals.c

$(OUT)/test_globalscripts: test_globalscripts.c $(ROOT)/source/script/globalscripts.c $(ROOT)/source/script/scriptlocals.c $(ROOT)/include/script/globalscripts.h $(ROOT)/include/script/scripttarget.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_globalscripts.c $(ROOT)/source/script/globalscripts.c $(ROOT)/source/script/scriptlocals.c

$(OUT)/test_scriptnames: test_scriptnames.c $(ROOT)/source/script/scriptnames.c $(ROOT)/include/script/scriptnames.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_scriptnames.c $(ROOT)/source/script/scriptnames.c

$(OUT)/test_gametime: test_gametime.c $(ROOT)/source/world/gametime.c $(ROOT)/include/world/gametime.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_gametime.c $(ROOT)/source/world/gametime.c -lm

# The console's compiler (OpenMW's, through source/script/consolecompile.cpp)
# and its arena, with the C interpreter.
CONSOLE_CPP := $(ROOT)/source/script/consolecompile.cpp $(ROOT)/source/script/consolearena.cpp
$(OUT)/test_consolecompile: test_consolecompile.cpp $(CONSOLE_CPP) $(OUT)/scriptvm_c.o $(OPENMW_SRC) $(ROOT)/include/script/consolecompile.h $(ROOT)/include/script/consolearena.h
	$(CXX) -std=c++20 -O1 -g -w -iquote ../../include -I $(OPENMW) -o $@ test_consolecompile.cpp \
		$(CONSOLE_CPP) $(OUT)/scriptvm.o $(OUT)/scriptfmt.o $(wildcard $(OPENMW)/components/compiler/*.cpp) \
		$(OPENMW)/components/misc/messageformatparser.cpp

$(OUT)/test_gmst: test_gmst.c check.h $(ROOT)/source/world/gmst.c $(ROOT)/include/world/gmst.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_gmst.c $(ROOT)/source/world/gmst.c

$(OUT)/test_relations: test_relations.c check.h $(ROOT)/source/world/relations.c \
		$(ROOT)/include/world/relations.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_relations.c $(ROOT)/source/world/relations.c

$(OUT)/test_talklog: test_talklog.c check.h $(ROOT)/source/game/talklog.c \
		$(ROOT)/include/game/talklog.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(MEMCHECK) -o $@ test_talklog.c $(ROOT)/source/game/talklog.c

$(OUT)/test_bookpages: test_bookpages.c check.h $(ROOT)/source/game/bookpages.c \
		$(ROOT)/include/game/bookpages.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(MEMCHECK) -o $@ test_bookpages.c $(ROOT)/source/game/bookpages.c

$(OUT)/test_journal: test_journal.c check.h $(ROOT)/source/game/journal.c \
		$(ROOT)/include/game/journal.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(MEMCHECK) -o $@ test_journal.c $(ROOT)/source/game/journal.c

ITEMSTORE := $(addprefix $(ROOT)/source/,world/itemstore.c game/itemfile.c core/dice.c core/pack.c)
$(OUT)/test_itemstore: test_itemstore.c check.h $(ITEMSTORE) $(ROOT)/include/world/itemstore.h \
		$(ROOT)/include/game/itemfile.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(MEMCHECK) -o $@ test_itemstore.c $(ITEMSTORE)
