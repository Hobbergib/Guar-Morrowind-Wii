# dialref: OpenMW's own dialogue filter, condition reader, topic links and
# disposition (third_party/openmw/apps/openmw/mwdialogue) beside Guar's
# (source/game), over the same made-up game (makeworld.py) and moments in it
# (dialref.cpp).
#
#   make -C tools/dialref check                 (make test runs it)
#   make -C tools/dialref real ESM="A.esm B.esm"   the player's own game

CXX    ?= c++
CC     ?= cc
PYTHON ?= python3
OUT    := build
GUAR   := ../..
OPENMW := $(GUAR)/third_party/openmw
STAND  := $(OUT)/stand
SEED   ?= 1
STATES ?= 4000

# Headers openmw_world.hpp stands in for: empty files, for #include to find.
EMPTY := $(addprefix $(STAND)/apps/openmw/, \
           mwbase/dialoguemanager.hpp mwbase/journal.hpp mwbase/mechanicsmanager.hpp \
           mwbase/scriptmanager.hpp mwbase/world.hpp mwworld/cellstore.hpp mwworld/class.hpp \
           mwworld/inventorystore.hpp mwworld/ptr.hpp mwmechanics/actorutil.hpp \
           mwmechanics/combat.hpp mwmechanics/creaturestats.hpp mwmechanics/magiceffects.hpp \
           mwmechanics/npcstats.hpp mwmechanics/mechanicsmanagerimp.hpp) \
         $(addprefix $(STAND)/components/, \
           esm/defs.hpp esm3/esmreader.hpp esm3/esmwriter.hpp esm3/variant.hpp esm3/loadcrea.hpp \
           esm3/loadfact.hpp esm3/loadmgef.hpp esm3/loadskil.hpp misc/concepts.hpp \
           translation/translation.hpp)

INCLUDES := -I $(OPENMW) -I $(OPENMW)/apps/openmw -I $(STAND) -I $(STAND)/apps/openmw \
            -I $(STAND)/apps/openmw/mwdialogue -I $(STAND)/apps/openmw/mwmechanics \
            -I $(STAND)/components/esm3
CXXFLAGS := -std=c++20 -O2 -w $(INCLUDES) -iquote $(GUAR)/include -iquote . -include openmw_world.hpp
CHECKED  := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS   := -std=gnu11 -O2 -g -Wall -Wextra $(CHECKED) -iquote $(GUAR)/include
OMW_OBJ  := $(addprefix $(OUT)/,filter.o selectwrapper.o keywordsearch.o dialoguecondition.o \
            loadinfo.o mechanicsmanager_disposition.o locals.o)
GUAR_OBJ := $(addprefix $(OUT)/,dialoguefile.o dialoguefilter.o topiclinks.o pack.o)
HEADERS  := openmw_world.hpp Makefile $(wildcard $(GUAR)/include/game/*.h)
EXE      := $(OUT)/dialref
DIRS     := $(sort $(dir $(EMPTY))) $(STAND)/apps/openmw/mwdialogue

.PHONY: all check real clean
all: $(EXE)

check: $(EXE)
	@$(PYTHON) makeworld.py --seed $(SEED) $(OUT)/world
	@$(EXE) $(OUT)/world/world.esm $(OUT)/world --states $(STATES) --seed $(SEED) --damage 3000

real: $(EXE)
	@$(PYTHON) makeworld.py --files $(ESM) -- $(OUT)/real
	@$(EXE) $(OUT)/real/world.esm $(OUT)/real --states $(STATES) --seed $(SEED)

$(EXE): $(OUT)/dialref.o $(OMW_OBJ) $(GUAR_OBJ)
	$(CXX) $(CHECKED) -o $@ $^

$(EMPTY):
	@mkdir -p $(DIRS)
	@touch $@

$(OUT)/dialref.o: dialref.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwdialogue/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwmechanics/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/esm3/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/compiler/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(GUAR)/source/game/%.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT)/pack.o: $(GUAR)/source/core/pack.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)
