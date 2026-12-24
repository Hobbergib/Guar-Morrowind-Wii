# physref: OpenMW's own movement code (third_party/openmw/apps/openmw/
# mwphysics, on Bullet) beside Guar's (source/physics), moved the same way
# through the same shapes and compared step by step (physref.cpp).
#
#   make -C tools/physref check    (make test runs it: the scenes, and 60
#                                   random walks each over land, over clutter
#                                   and in water)
#   make -C tools/physref survey   (300 of each: about 30 s)
#
# Needs Bullet built with double precision, as OpenMW uses it (Debian and
# Ubuntu: libbullet-dev, whose -float64 libraries are that build; elsewhere
# a Bullet whose pkg-config flags define BT_USE_DOUBLE_PRECISION), and
# OpenSceneGraph (libopenscenegraph-dev; OpenMW's vectors and quaternions).
# Without them it says so and skips: Ubuntu's single-precision Bullet
# differs from OpenMW's by enough to blur the comparison.

CXX      ?= c++
CC       ?= cc
OUT      := build
OPENMW   := ../../third_party/openmw
GUAR     := ../..

FLOAT64  := $(firstword $(wildcard /usr/lib/*/libBulletCollision-float64.so /usr/lib/libBulletCollision-float64.so))
ifneq ($(FLOAT64),)
BULLET_CFLAGS := -DBT_USE_DOUBLE_PRECISION -I/usr/include/bullet
BULLET_LIBS   := -lBulletCollision-float64 -lLinearMath-float64
else
PKG_CFLAGS := $(shell pkg-config --cflags bullet 2>/dev/null)
ifneq ($(findstring BT_USE_DOUBLE_PRECISION,$(PKG_CFLAGS)),)
BULLET_CFLAGS := $(PKG_CFLAGS)
BULLET_LIBS   := $(shell pkg-config --libs-only-L bullet 2>/dev/null) -lBulletCollision -lLinearMath
endif
endif
OSG      := $(firstword $(wildcard /usr/include/osg/Quat /usr/local/include/osg/Quat))
READY    := $(and $(BULLET_LIBS),$(OSG))

CXXFLAGS := -std=c++20 -O2 -w $(BULLET_CFLAGS) -I $(OPENMW) -I $(OPENMW)/apps/openmw -I $(GUAR)/include
CFLAGS   := -std=gnu11 -O2 -Wall -Wextra -I $(GUAR)/include
OMW_SRC  := $(addprefix $(OPENMW)/apps/openmw/mwphysics/,movementsolver.cpp stepper.cpp trace.cpp \
            actorconvexcallback.cpp contacttestwrapper.cpp)
OMW_OBJ  := $(patsubst $(OPENMW)/apps/openmw/mwphysics/%.cpp,$(OUT)/obj/%.o,$(OMW_SRC))
GUAR_OBJ := $(OUT)/obj/mover.o $(OUT)/obj/sweep.o $(OUT)/obj/actorsweep.o $(OUT)/obj/landgrid.o \
            $(OUT)/obj/ray.o $(OUT)/obj/bulletcast.o
HEADERS  := $(wildcard $(OPENMW)/apps/openmw/*/*.hpp $(OPENMW)/apps/openmw/*/*.h \
            $(OPENMW)/components/misc/*.hpp $(OPENMW)/components/esm3/*.hpp \
            $(OPENMW)/components/bullethelpers/*.hpp $(GUAR)/include/physics/*.h)
EXE      := $(OUT)/physref

.PHONY: all check survey clean
ifeq ($(READY),)
all check survey:
	@echo "physref: skipped: comparing with OpenMW's own physics needs Bullet with double"
	@echo "  precision and OpenSceneGraph (Debian/Ubuntu: sudo apt install libbullet-dev"
	@echo "  libopenscenegraph-dev). See tools/physref/Makefile."
else
all: $(EXE)

# The scenes at 60 frames a second (a physics step each) and 30 (two), then
# random walks over rolling land and among crates, planks and tipped slabs,
# and swims and flights in and round water: what differs, and the summaries.
WALKS   = 60
survey: WALKS = 300
check survey: $(EXE)
	@$(EXE) --frames 1 --quiet
	@$(EXE) --frames 2 --quiet
	@$(EXE) --land $(WALKS) --quiet
	@$(EXE) --clutter $(WALKS) --quiet
	@$(EXE) --water $(WALKS) --quiet

$(EXE): $(OUT)/obj/physref.o $(OMW_OBJ) $(GUAR_OBJ)
	$(CXX) -o $@ $^ $(BULLET_LIBS) -losg

$(OUT)/obj/physref.o: physref.cpp $(HEADERS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

$(OUT)/obj/%.o: $(OPENMW)/apps/openmw/mwphysics/%.cpp $(HEADERS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c -o $@ $<

# Guar's own copy of Bullet's contact code (third_party/bullet), in its
# namespace: OpenMW's side uses the PC's.
$(OUT)/obj/bulletcast.o: $(GUAR)/source/physics/bulletcast.cpp $(HEADERS) \
		$(shell find $(GUAR)/third_party/bullet -name '*.h' -o -name '*.cpp')
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -O2 -Wall -Wextra -iquote $(GUAR)/include -isystem $(GUAR)/third_party/bullet \
		-c -o $@ $<

$(OUT)/obj/%.o: $(GUAR)/source/physics/%.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c -o $@ $<
endif

clean:
	rm -rf $(OUT)
