# airef: OpenMW's own wandering, travelling, following and escorting actors
# (third_party/openmw/apps/openmw/mwmechanics: AiSequence, AiWander, AiTravel,
# AiFollow, AiEscort, AiPackage, PathFinder, PathgridGraph, ObstacleCheck, and
# Actors' greeting)
# beside Guar's (source/ai), in the same made-up places with the same random
# numbers, compared step by step (airef.cpp).
#
#   make -C tools/airef check     (make test runs it)
#   make -C tools/airef survey    (more places, for longer)
#
# Needs OpenSceneGraph (libopenscenegraph-dev; OpenMW's vectors and
# matrices). Without it, it says so and skips.

CXX    ?= c++
CC     ?= cc
OUT    := build
GUAR   := ../..
OPENMW := $(GUAR)/third_party/openmw
STAND  := $(OUT)/stand
OSG    := $(firstword $(wildcard /usr/include/osg/Matrixf /usr/local/include/osg/Matrixf))

# Headers openmw_world.hpp stands in for: empty files, for #include to find.
EMPTY := $(addprefix $(STAND)/apps/openmw/, \
           mwbase/luamanager.hpp mwbase/mechanicsmanager.hpp mwbase/world.hpp \
           mwphysics/raycasting.hpp mwworld/cellstore.hpp mwworld/class.hpp \
           mwworld/containerstore.hpp mwworld/datetimemanager.hpp mwworld/ptr.hpp \
           mwworld/worldmodel.hpp mwmechanics/actorutil.hpp mwmechanics/character.hpp) \
         $(addprefix $(STAND)/components/, \
           detournavigator/agentbounds.hpp detournavigator/areatype.hpp detournavigator/debug.hpp \
           detournavigator/navigator.hpp detournavigator/navigatorutils.hpp esm/esmbridge.hpp \
           esm/defs.hpp esm/util.hpp esm3/actoridconverter.hpp esm3/aisequence.hpp \
           esm3/loadcell.hpp esm3/loaddoor.hpp esm3/loadland.hpp esm3/loadnpc.hpp \
           esm3/loadpgrd.hpp esm4/loadcell.hpp misc/algorithm.hpp misc/math.hpp misc/mathutil.hpp \
           sceneutil/positionattitudetransform.hpp settings/values.hpp)

STATS  := $(STAND)/apps/openmw/mwmechanics/creaturestats.hpp
COMBAT := $(addprefix $(STAND)/apps/openmw/mwmechanics/,aicombat.hpp aicombataction.hpp aipursue.hpp)

INCLUDES := -I $(OPENMW) -I $(OPENMW)/apps/openmw -I $(STAND) -I $(STAND)/apps/openmw/mwmechanics
CXXFLAGS := -std=c++20 -O2 -w $(INCLUDES) -iquote $(GUAR)/include -iquote . \
            -include openmw_world.hpp
CFLAGS   := -std=gnu11 -O2 -Wall -Wextra -iquote $(GUAR)/include
OMW_AI   := aisequence.o aiwander.o aitravel.o aifollow.o aiescort.o aiactivate.o aiavoiddoor.o \
            aipackage.o actors_greeting.o \
            pathfinding.o obstacle.o steering.o
OMW_OBJ  := $(addprefix $(OUT)/,$(OMW_AI) pathgrid_omw.o rng_omw.o)
GUAR_OBJ := $(addprefix $(OUT)/,sequence.o greeting.o wander.o travel.o follow.o pathwalk.o pathgrid.o dice.o \
            character.o animplay.o animset.o)
HEADERS  := openmw_world.hpp openmw_combat.hpp Makefile $(wildcard $(GUAR)/include/ai/*.h $(GUAR)/include/scene/a*.h \
            $(GUAR)/include/scene/character.h $(GUAR)/include/core/dice.h \
            $(OPENMW)/apps/openmw/mwmechanics/*.hpp $(OPENMW)/components/misc/*.hpp)
EXE      := $(OUT)/airef

.PHONY: all check survey clean
ifeq ($(OSG),)
all check survey:
	@echo "airef: skipped: comparing with OpenMW's own AI needs OpenSceneGraph"
	@echo "  (Debian/Ubuntu: sudo apt install libopenscenegraph-dev)."
else
all: $(EXE)

# Step by step at 60 a second; then how much they do when Guar's think as
# seldom as near ones and far ones do in the game.
check: $(EXE)
	@$(EXE) --places 400 --errands 400 --minutes 3
	@$(EXE) --places 400 --errands 400 --minutes 6 --every 0.0666667
	@$(EXE) --places 400 --errands 400 --minutes 6 --every 0.3333333

# (One in some 15,000 errands ends up with a door exactly behind it, whose
# angle has no number in OpenMW when it rounds past 180 degrees: it counts as
# in front there.)
survey: $(EXE)
	@$(EXE) --places 4000 --errands 4000 --minutes 10

$(EXE): $(OUT)/airef.o $(OMW_OBJ) $(GUAR_OBJ)
	$(CXX) -o $@ $^ -losg

$(EMPTY):
	@mkdir -p $(dir $@)
	@touch $@

$(COMBAT): openmw_combat.hpp
	@mkdir -p $(dir $@)
	@printf '#include "openmw_combat.hpp"\n' > $@

$(STATS): Makefile
	@mkdir -p $(dir $@)
	@printf '#include "apps/openmw/mwmechanics/aisequence.hpp"\n' > $@

$(OUT)/airef.o: airef.cpp ../../tests/host/setmaker.h $(HEADERS) | $(EMPTY) $(COMBAT) $(STATS)
	$(CXX) $(CXXFLAGS) -iquote $(GUAR)/tests/host -c -o $@ $<

$(OUT)/pathgrid_omw.o: $(OPENMW)/apps/openmw/mwmechanics/pathgrid.cpp $(HEADERS) | $(EMPTY) $(COMBAT) $(STATS)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OUT)/rng_omw.o: $(OPENMW)/components/misc/rng.cpp $(HEADERS) | $(EMPTY)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(addprefix $(OUT)/,$(OMW_AI)): $(OUT)/%.o: \
		$(OPENMW)/apps/openmw/mwmechanics/%.cpp $(HEADERS) | $(EMPTY) $(COMBAT) $(STATS)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

# Guar's own.
vpath %.c $(GUAR)/source/ai $(GUAR)/source/core $(GUAR)/source/scene
$(GUAR_OBJ): $(OUT)/%.o: %.c $(HEADERS)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -c -o $@ $<
endif

clean:
	rm -rf $(OUT)
