# dialref: OpenMW's own dialogue filter, condition reader, topic links and
# disposition (third_party/openmw/apps/openmw/mwdialogue) beside Guar's
# (source/game), over the same made-up game (makeworld.py) and moments in it
# (dialref.cpp); and whole talks, with its journal and what its window shows of
# it, script functions, compiler and interpreter (talks.cpp).
#
#   make -C tools/dialref check                 (make test runs it)
#   make -C tools/dialref real DATA=".../Data Files"   the player's own game

CXX    ?= c++
CC     ?= cc
PYTHON ?= python3
OUT    := build
GUAR   := ../..
OPENMW := $(GUAR)/third_party/openmw
STAND  := $(OUT)/stand
SEED   ?= 1
STATES ?= 4000
TALKS  ?= 4000
SCRIPTC := ../scriptc/build/scriptc

# Headers openmw_world.hpp stands in for: empty files, for #include to find.
EMPTY := $(addprefix $(STAND)/apps/openmw/, \
           mwbase/luamanager.hpp mwbase/mechanicsmanager.hpp mwbase/scriptmanager.hpp \
           mwbase/soundmanager.hpp mwbase/windowmanager.hpp mwbase/world.hpp mwscript/compilercontext.hpp \
           mwworld/datetimemanager.hpp MyGUI_LanguageManager.h \
           mwscript/dialogueextensions.hpp mwscript/extensions.hpp mwscript/interpretercontext.hpp \
           mwscript/ref.hpp mwworld/cellstore.hpp mwworld/class.hpp mwworld/containerstore.hpp \
           mwworld/globals.hpp mwworld/inventorystore.hpp mwworld/ptr.hpp mwmechanics/actorutil.hpp \
           mwmechanics/combat.hpp mwmechanics/creaturestats.hpp mwmechanics/magiceffects.hpp \
           mwmechanics/npcstats.hpp mwmechanics/mechanicsmanagerimp.hpp) \
         $(addprefix $(STAND)/components/, \
           esm/defs.hpp esm3/esmreader.hpp esm3/esmwriter.hpp esm3/variant.hpp esm3/loadcrea.hpp \
           esm3/dialoguestate.hpp esm3/journalentry.hpp esm3/loadfact.hpp esm3/loadmgef.hpp \
           esm3/loadskil.hpp esm3/queststate.hpp misc/concepts.hpp misc/resourcehelpers.hpp \
           settings/values.hpp translation/translation.hpp)
GCTYPES := $(STAND)/guar/gctypes.h # libogc's names for numbers

INCLUDES := -I $(OPENMW) -I $(OPENMW)/apps/openmw -I $(STAND) -I $(STAND)/apps/openmw \
            -I $(STAND)/apps/openmw/mwdialogue -I $(STAND)/apps/openmw/mwmechanics \
            -I $(STAND)/apps/openmw/mwscript -I $(STAND)/components/esm3 -I $(STAND)/guar
CXXFLAGS := -std=c++20 -O2 -w $(INCLUDES) -iquote $(GUAR)/include -iquote . -include openmw_world.hpp
CHECKED  := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS   := -std=gnu11 -O2 -g -Wall -Wextra $(CHECKED) -iquote $(GUAR)/include -I $(STAND)/guar
OMW_OBJ  := $(addprefix $(OUT)/,filter.o selectwrapper.o keywordsearch.o dialoguecondition.o \
            loadinfo.o mechanicsmanager_disposition.o dialoguemanagerimp.o journalimp.o journalentry.o \
            quest.o topic.o journalviewmodel.o dialogueextensions.o interpreter.o installopcodes.o runtime.o defines.o \
            messageformatparser.o) \
            $(patsubst $(OPENMW)/components/compiler/%.cpp,$(OUT)/%.o, \
              $(wildcard $(OPENMW)/components/compiler/*.cpp))
GUAR_OBJ := $(addprefix $(OUT)/,dialoguefile.o dialoguefilter.o topiclinks.o talk.o journal.o journalbook.o \
            pack.o \
            scriptvm.o scriptfmt.o scripttalk.o scriptlocals.o)
HEADERS  := openmw_world.hpp dialref.hpp Makefile $(wildcard $(GUAR)/include/game/*.h \
              $(GUAR)/include/script/*.h $(GUAR)/include/core/*.h $(GUAR)/include/world/*.h)
EXE      := $(OUT)/dialref
DIRS     := $(sort $(dir $(EMPTY))) $(STAND)/apps/openmw/mwdialogue

.PHONY: all check real clean
all: $(EXE)

check: $(EXE) $(SCRIPTC)
	@$(PYTHON) makeworld.py --seed $(SEED) $(OUT)/world
	@$(EXE) $(OUT)/world/world.esm $(OUT)/world --states $(STATES) --talks $(TALKS) --seed $(SEED) \
		--damage 3000

real: $(EXE) $(SCRIPTC)
	@set --; for f in Morrowind Tribunal Bloodmoon; do \
		[ ! -f "$(DATA)/$$f.esm" ] || set -- "$$@" "$(DATA)/$$f.esm"; done; \
	$(PYTHON) makeworld.py --files "$$@" -- $(OUT)/real
	@$(EXE) $(OUT)/real/world.esm $(OUT)/real --states $(STATES) --talks $(TALKS) --seed $(SEED)

$(SCRIPTC):
	@$(MAKE) -s -C ../scriptc

$(EXE): $(OUT)/dialref.o $(OUT)/talks.o $(OMW_OBJ) $(GUAR_OBJ)
	$(CXX) $(CHECKED) -o $@ $^

$(EMPTY):
	@mkdir -p $(DIRS)
	@touch $@

$(GCTYPES):
	@mkdir -p $(dir $@)
	@printf '#include <stdbool.h>\n#include <stdint.h>\ntypedef uint8_t u8;\ntypedef uint16_t u16;\n' > $@
	@printf 'typedef uint32_t u32;\ntypedef int16_t s16;\ntypedef int32_t s32;\ntypedef float f32;\n' >> $@

$(OUT)/dialref.o: dialref.cpp $(HEADERS) | $(EMPTY) $(GCTYPES)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/talks.o: talks.cpp $(HEADERS) | $(EMPTY) $(GCTYPES)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwscript/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/interpreter/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/components/misc/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwdialogue/%.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<
$(OUT)/%.o: $(OPENMW)/apps/openmw/mwgui/%.cpp $(HEADERS) | $(EMPTY)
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
$(OUT)/%.o: $(GUAR)/source/script/%.c $(HEADERS) | $(GCTYPES)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
$(OUT)/pack.o: $(GUAR)/source/core/pack.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf $(OUT)
