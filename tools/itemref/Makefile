# itemref: OpenMW's own container store, levelled lists and item functions
# (third_party/openmw/apps/openmw) beside Guar's (source/world/itemstore.c,
# source/game/itemfile.c, source/script/scriptitems.c), over the same made-up
# games of items (makeworld.py), with the same scripts and dice.
#
#   make -C tools/itemref check                    (make test runs it)
#   make -C tools/itemref real DATA=".../Data Files"   the player's own game

CXX    ?= c++
CC     ?= cc
PYTHON ?= python3
OUT    := build
GUAR   := ../..
OPENMW := $(GUAR)/third_party/openmw
STAND  := $(OUT)/stand
SEEDS  ?= 1 2 3 4 5 6 7 8
STEPS  ?= 20000
REAL_STEPS ?= 600 # everyone in the game is looked at each hundred: a minute

# Headers openmw_world.hpp stands in for: empty files, for #include to find.
EMPTY := $(addprefix $(STAND)/apps/openmw/, \
           MyGUI_LanguageManager.h MyGUI_UString.h mwbase/windowmanager.hpp mwbase/world.hpp \
           mwmechanics/actorutil.hpp mwmechanics/creaturestats.hpp mwmechanics/recharge.hpp \
           mwmechanics/spellutil.hpp mwscript/interpretercontext.hpp mwscript/ref.hpp \
           mwworld/action.hpp mwworld/cellreflist.hpp mwworld/class.hpp mwworld/inventorystore.hpp \
           mwworld/livecellref.hpp mwworld/localscripts.hpp mwworld/manualref.hpp mwworld/player.hpp \
           mwworld/refdata.hpp mwworld/worldmodel.hpp) \
         $(addprefix $(STAND)/components/, \
           $(addprefix esm3/load,alch.hpp appa.hpp armo.hpp book.hpp clot.hpp cont.hpp crea.hpp ench.hpp \
             ingr.hpp levlist.hpp ligh.hpp lock.hpp misc.hpp prob.hpp repa.hpp skil.hpp weap.hpp) \
           esm3/inventorystate.hpp sceneutil/positionattitudetransform.hpp)
GCTYPES := $(STAND)/guar/gctypes.h # libogc's names for numbers

INCLUDES := -I $(OPENMW) -I $(OPENMW)/apps/openmw -I $(STAND) -I $(STAND)/apps/openmw \
            -I $(STAND)/apps/openmw/mwmechanics -I $(STAND)/apps/openmw/mwscript -I $(STAND)/apps/openmw/mwworld -I $(STAND)/guar
CXXFLAGS := -std=c++20 -O2 -w $(INCLUDES) -iquote $(GUAR)/include -iquote . -include openmw_world.hpp
CHECKED  := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS   := -std=gnu11 -O2 -g -Wall -Wextra $(CHECKED) -iquote $(GUAR)/include -I $(STAND)/guar
OMW_OBJ  := $(addprefix $(OUT)/,containerextensions.o containerstore.o levelledlist.o rng.o interpreter.o \
            installopcodes.o runtime.o defines.o messageformatparser.o) \
            $(patsubst $(OPENMW)/components/compiler/%.cpp,$(OUT)/%.o, \
              $(wildcard $(OPENMW)/components/compiler/*.cpp))
GUAR_OBJ := $(addprefix $(OUT)/,itemfile.o itemstore.o scriptitems.o scriptvm.o scriptfmt.o dice.o pack.o)
HEADERS  := openmw_world.hpp Makefile $(wildcard $(GUAR)/include/game/item*.h $(GUAR)/include/world/*.h \
              $(GUAR)/include/script/*.h $(GUAR)/include/core/*.h)
EXE      := $(OUT)/itemref

.PHONY: all check real clean
all: $(EXE)

check: $(EXE)
	@for seed in $(SEEDS); do \
		$(PYTHON) makeworld.py --seed $$seed $(OUT)/world$$seed && \
		$(EXE) $(OUT)/world$$seed --steps $(STEPS) --seed $$seed --damage 1000 || exit 1; done

real: $(EXE)
	@set --; for f in Morrowind Tribunal Bloodmoon; do \
		[ ! -f "$(DATA)/$$f.esm" ] || set -- "$$@" "$(DATA)/$$f.esm"; done; \
	$(PYTHON) makeworld.py --files "$$@" -- $(OUT)/real
	@$(EXE) $(OUT)/real --steps $(REAL_STEPS)

$(EXE): $(OUT)/itemref.o $(OMW_OBJ) $(GUAR_OBJ)
	$(CXX) $(CHECKED) -o $@ $^

$(EMPTY):
	@mkdir -p $(sort $(dir $(EMPTY)))
	@touch $@

$(GCTYPES):
	@mkdir -p $(dir $@)
	@printf '#include <stdbool.h>\n#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\n' > $@
	@printf 'typedef uint32_t u32;\ntypedef int16_t s16;\ntypedef int32_t s32;\ntypedef float f32;\n' >> $@

$(OUT)/itemref.o: itemref.cpp $(HEADERS) | $(EMPTY) $(GCTYPES)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwscript/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwworld/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwmechanics/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/interpreter/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/misc/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/compiler/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(GUAR)/source/game/%.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT)/%.o: $(GUAR)/source/world/%.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT)/%.o: $(GUAR)/source/script/%.c $(HEADERS) | $(GCTYPES)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT)/%.o: $(GUAR)/source/core/%.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)
