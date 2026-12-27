#---------------------------------------------------------------------------------
# guar - Wii engine build (devkitPPC + libogc)
#
#   make doctor     check that everything needed is installed (see docs/development.md)
#   make test       run the converter and host-side tests
#   make format     format C (clang-format) and Python (ruff) code
#   make            build guar.dol
#   make clean      remove build output
#   make dolphin    build and launch in Dolphin (override with DOLPHIN=...)
#   make run        build and send to the Homebrew Channel over Wi-Fi (needs WIILOAD)
#   make wiicheck   check the Homebrew Channel answers on WIILOAD, without sending
#   make package    build dist/apps/guar/ ready to copy to an SD card
#   make sd         build and copy to the SD card (override with SD=...)
#   make sdlog      show the log of the last run from the SD card, and fetch
#                   its screenshots into shots/ (PREV=1: the run before)
#---------------------------------------------------------------------------------
.SUFFIXES:

# The command that starts Dolphin. For the Flatpak build use:
#   make dolphin DOLPHIN="flatpak run org.DolphinEmu.dolphin-emu"
DOLPHIN ?= dolphin-emu

# Where `make sd` copies the app and `make sdlog` reads the log: the card
# named WII, where Linux desktops mount it. Override with SD=/path/to/card.
SD ?= /run/media/$(USER)/WII
# Converted game data (guarconv mesh convert --out converted/data); never
# committed, since it's made from the game's files.
DATA ?= converted/data

# These goals work without devkitPro. When only they are requested, the Wii
# build setup below is skipped entirely. They are defined at the bottom of
# the file so none of them becomes the default goal.
NO_TOOLCHAIN_GOALS := doctor scriptc physref airef dialref itemref test format format-check sdlog sddata wiicheck
ifneq ($(MAKECMDGOALS),)
ifeq ($(filter-out $(NO_TOOLCHAIN_GOALS),$(MAKECMDGOALS)),)
SKIP_WII_BUILD := 1
endif
endif

ifndef SKIP_WII_BUILD

ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set. Install devkitPro (see "Setup" in docs/development.md), then log out and back in, or run: source /etc/profile.d/devkit-env.sh)
endif
ifeq ($(strip $(DEVKITPPC)),)
$(error DEVKITPPC is not set. Install devkitPro (see "Setup" in docs/development.md), then log out and back in, or run: source /etc/profile.d/devkit-env.sh)
endif

include $(DEVKITPPC)/wii_rules

#---------------------------------------------------------------------------------
# Project layout
# Note: object files are flattened into build/, so every .c file needs a
# unique name even across subfolders.
#---------------------------------------------------------------------------------
TARGET    := guar
BUILD     := build
SOURCES   := source source/ai source/audio source/core source/gfx source/input source/physics source/scene source/world source/ui source/script source/game \
             third_party/openmw/components/compiler third_party/openmw/components/misc
DATA      := data
INCLUDES  := include

#---------------------------------------------------------------------------------
# Compiler and linker flags
#---------------------------------------------------------------------------------
CFLAGS    = -g -O2 -Wall -Wextra -std=gnu11 $(MACHDEP) $(INCLUDE)
# C++ is only for others' code: OpenMW's script compiler, for the console
# (source/script/consolecompile.cpp), small rather than fast, its unused
# parts dropped; and Bullet's contact code (bulletcast.o, below).
CXXFLAGS  = -g -Os -w -std=c++20 -ffunction-sections -fdata-sections $(MACHDEP) $(INCLUDE) \
            -I$(CURDIR)/../third_party/openmw
LDFLAGS   = -g $(MACHDEP) -Wl,--gc-sections -Wl,-Map,$(notdir $@).map

LIBS      := -lwiikeyboard -lfat -lasnd -lwiiuse -lbte -logc -lm
LIBDIRS   :=

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                   $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)

CFILES    := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
# OpenMW's rng.cpp is only for tools/airef; Guar's is core/dice.c.
CPPFILES  := $(filter-out rng.cpp,$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp))))
SFILES    := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.S)))
BINFILES  := $(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

ifeq ($(strip $(CPPFILES)),)
	export LD := $(CC)
else
	export LD := $(CXX)
endif

export OFILES_BIN     := $(addsuffix .o,$(BINFILES))
export OFILES_SOURCES := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.S=.o)
export OFILES         := $(OFILES_BIN) $(OFILES_SOURCES)
export HFILES         := $(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE  := $(foreach dir,$(INCLUDES),-iquote $(CURDIR)/$(dir)) \
                   $(foreach dir,$(LIBDIRS),-I$(dir)/include) \
                   -I$(CURDIR)/$(BUILD) \
                   -I$(LIBOGC_INC)

export LIBPATHS := -L$(LIBOGC_LIB) $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: $(BUILD) clean run dolphin package sd

# build/build_version.h holds the git version (like "798e942", plus
# "-dirty" with uncommitted changes). It's rewritten only when the version
# changes, so only buildinfo.c recompiles. The game shows it on screen.
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@v=$$(git describe --always --dirty 2>/dev/null || echo unknown); \
	printf '#define GUAR_BUILD_VERSION "%s"\n' "$$v" > $@/build_version.h.new; \
	cmp -s $@/build_version.h.new $@/build_version.h || mv $@/build_version.h.new $@/build_version.h; \
	rm -f $@/build_version.h.new
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).dol dist

RUN_TIMEOUT ?= 60
run: $(BUILD)
	@if [ -z "$$WIILOAD" ]; then \
		echo "Set WIILOAD to your Wii's address first, e.g.: export WIILOAD=tcp:192.168.1.50"; \
		exit 1; \
	fi
	@echo "Sending $(OUTPUT).dol to $$WIILOAD (the Homebrew Channel must be open on the Wii)..."
	@timeout $(RUN_TIMEOUT) $(DEVKITPRO)/tools/bin/wiiload $(OUTPUT).dol || { \
		echo "No answer from the Wii in $(RUN_TIMEOUT) s. Check that:"; \
		echo "  - the Homebrew Channel is open on its main screen (not inside an app);"; \
		echo "  - $$WIILOAD is the Wii's address now (ping it: ping -c 3 $${WIILOAD#tcp:});"; \
		echo "  - the PC and the Wii are on the same network (not a guest network)."; \
		echo "docs/testing.md, \"Sending builds over Wi-Fi\", has more. make sd still works."; \
		exit 1; }

dolphin: $(BUILD)
	$(DOLPHIN) -e $(OUTPUT).dol

package: $(BUILD)
	@mkdir -p dist/apps/$(TARGET)
	@cp $(OUTPUT).dol dist/apps/$(TARGET)/boot.dol
	@cp hbc/meta.xml dist/apps/$(TARGET)/meta.xml
	@if [ -f hbc/icon.png ]; then \
		cp hbc/icon.png dist/apps/$(TARGET)/icon.png; \
		size=$$(python3 -c "import struct; d = open('hbc/icon.png', 'rb').read(24); print('%dx%d' % struct.unpack('>II', d[16:24]) if d[1:4] == b'PNG' else 'not a PNG')" 2>/dev/null); \
		if [ "$$size" = "128x48" ]; then echo "icon: hbc/icon.png"; \
		else echo "icon: hbc/icon.png is $${size:-unreadable}; the Homebrew Channel expects a 128x48 PNG"; fi; \
	else \
		echo "icon: none (save a 128x48 PNG as hbc/icon.png to show one)"; \
	fi
	@echo packaged to dist/apps/$(TARGET)

sd: package
	@if [ ! -d "$(SD)" ]; then \
		echo "No SD card at $(SD)."; \
		echo "Insert it and open it in the file manager so it gets mounted, then try again."; \
		echo "If it has another name: make sd SD=/run/media/$(USER)/NAME"; \
		exit 1; \
	fi
	@mkdir -p "$(SD)/apps"
	@cp -r dist/apps/$(TARGET) "$(SD)/apps/"
	@sync
	@echo "Copied build $$(cut -d'"' -f2 $(BUILD)/build_version.h) to $(SD)/apps/$(TARGET)."
	@echo "Eject the card in the file manager before taking it out."

#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------

DEPENDS := $(OFILES:.o=.d)

# How a body moves rounds as OpenMW's does on a PC: no fused multiply-adds,
# which round once where a PC rounds twice. Bullet's contact code
# (third_party/bullet, compiled inside bulletcast.cpp) runs several times a
# frame: fast rather than small.
sweep.o mover.o actorsweep.o landgrid.o ray.o: CFLAGS += -ffp-contract=off
bulletcast.o: CXXFLAGS := -g -O2 -Wall -Wextra -std=c++20 -ffp-contract=off -fno-exceptions -fno-rtti \
            -ffunction-sections -fdata-sections $(MACHDEP) $(INCLUDE) -isystem $(CURDIR)/../third_party/bullet

# elf2dol can leave the last section's size short of a 32-byte multiple.
# Loaders read sections in 32-byte units, and current Dolphin refuses to boot
# a DOL whose rounded-up section runs past the end of the file, so pad it.
$(OUTPUT).dol: $(OUTPUT).elf
	@echo output ... $(notdir $@)
	@elf2dol $< $@
	@size=$$(wc -c < $@); pad=$$(( (32 - size % 32) % 32 )); \
	if [ $$pad -ne 0 ]; then head -c $$pad /dev/zero >> $@; fi

$(OUTPUT).elf: $(OFILES)

$(OFILES_SOURCES) : $(HFILES)

# Files in data/ are embedded into the binary (e.g. foo.bin -> foo_bin.h).
%.bin.o %_bin.h : %.bin
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

endif # SKIP_WII_BUILD

#---------------------------------------------------------------------------------
# Targets that don't need devkitPro
#---------------------------------------------------------------------------------
# Tracked files plus new ones not yet committed (but not gitignored ones).
# Others' code (third_party/) keeps its own look.
C_SOURCES = $(shell git ls-files --cached --others --exclude-standard '*.c' '*.h' ':!third_party')

# Formatters are pinned so every contributor gets identical output. They're
# installed into a private virtualenv (.tools/) on first use.
TOOLS        := .tools
CLANG_FORMAT := $(TOOLS)/bin/clang-format
RUFF         := $(TOOLS)/bin/ruff

$(TOOLS)/.installed: tools/requirements-dev.txt
	python3 -m venv $(TOOLS)
	$(TOOLS)/bin/pip install --quiet --requirement tools/requirements-dev.txt
	@touch $@

# Scripted runs of the game in Dolphin, no Wii needed (tools/autotest.py):
# a made-up game (tests/game/make_world.py) and every script in tests/game/.
# Needs Dolphin built headless: DOLPHIN_NOGUI=/path/to/dolphin-emu-nogui
# (docs/testing.md, "Automated runs"). autotest-shots runs the scripts in
# tests/game/shots/ with Dolphin drawing (Vulkan), and saves their
# screenshots in build/autotest/shots/ as PNGs.
AUTOTEST := build/autotest
autotest-world: $(BUILD) scriptc
	@rm -rf "$(AUTOTEST)/Data Files"
	python3 tests/game/make_world.py "$(AUTOTEST)/Data Files"
	@python3 tools/converter/guarconv.py pack build --data "$(AUTOTEST)/Data Files" \
		--out $(AUTOTEST)/guar.pak > $(AUTOTEST)/pack.log 2>&1 || (cat $(AUTOTEST)/pack.log; exit 1)

autotest: autotest-world
	python3 tools/autotest.py --pack $(AUTOTEST)/guar.pak --user $(AUTOTEST)/dolphin \
		--dol $(OUTPUT).dol tests/game/*.txt

autotest-shots: autotest-world
	@rm -rf $(AUTOTEST)/shots
	python3 tools/autotest.py --pack $(AUTOTEST)/guar.pak --user $(AUTOTEST)/dolphin \
		--dol $(OUTPUT).dol --shots $(AUTOTEST)/shots tests/game/shots/*.txt

.PHONY: doctor scriptc physref airef dialref itemref test format format-check sdlog wiicheck autotest autotest-world autotest-shots
doctor:
	@sh tools/doctor.sh

# The converter's script compiler (OpenMW's, tools/scriptc), for the PC.
# The PC's compiler, not devkitPPC's: its base_tools exports CXX, which the
# sub-make would otherwise inherit and build a PowerPC scriptc.
HOSTCXX ?= c++
scriptc:
	@$(MAKE) --no-print-directory -C tools/scriptc CXX=$(HOSTCXX)

# OpenMW's own movement code beside Guar's (tools/physref), when the PC has
# Bullet (double precision) and OpenSceneGraph; it says so and skips if not.
HOSTCC ?= cc
physref:
	@$(MAKE) --no-print-directory -C tools/physref check CXX=$(HOSTCXX) CC=$(HOSTCC)

# OpenMW's own actors beside Guar's (tools/airef), when the PC has
# OpenSceneGraph; else it says so and skips.
airef:
	@$(MAKE) --no-print-directory -C tools/airef check CXX=$(HOSTCXX) CC=$(HOSTCC)

# OpenMW's own dialogue filter beside Guar's (tools/dialref).
dialref:
	@$(MAKE) --no-print-directory -C tools/dialref check CXX=$(HOSTCXX) CC=$(HOSTCC)

# OpenMW's own container store and item functions beside Guar's (tools/itemref).
itemref:
	@$(MAKE) --no-print-directory -C tools/itemref check CXX=$(HOSTCXX) CC=$(HOSTCC)

test: scriptc
	python3 -m unittest discover -s tools/converter/tests
	$(MAKE) --no-print-directory -C tests/host
	@$(MAKE) --no-print-directory -C tools/physref check CXX=$(HOSTCXX) CC=$(HOSTCC)
	@$(MAKE) --no-print-directory -C tools/airef check CXX=$(HOSTCXX) CC=$(HOSTCC)
	@$(MAKE) --no-print-directory -C tools/dialref check CXX=$(HOSTCXX) CC=$(HOSTCC)
	@$(MAKE) --no-print-directory -C tools/itemref check CXX=$(HOSTCXX) CC=$(HOSTCC)

sddata:
	@if [ ! -d "$(SD)" ]; then \
		echo "No SD card at $(SD). Insert it and open it in the file manager, then try again."; \
		exit 1; \
	fi
	@if [ ! -f "$(DATA)/guar.pak" ] && [ ! -f "$(DATA)/models.txt" ]; then \
		echo "Nothing converted in $(DATA) yet. See \"Model viewer\" in docs/development.md."; \
		exit 1; \
	fi
	@mkdir -p "$(SD)/guar/data"
	@echo "Copying $(DATA) to $(SD)/guar/data ($$(du -sh "$(DATA)" | cut -f1))..."
	@cp -r "$(DATA)/." "$(SD)/guar/data/"
	@sync
	@if [ -f "$(DATA)/guar.pak" ]; then echo "Copied the pack (guar.pak); the Wii uses it instead of loose files."; \
	else echo "Copied $$(wc -l < "$(DATA)/models.txt") models (and their textures)."; fi
	@echo "Eject the card in the file manager before taking it out."

# Whether the Homebrew Channel answers on WIILOAD (port 4299), in 3 s.
wiicheck:
	@if [ -z "$$WIILOAD" ]; then \
		echo "Set WIILOAD to your Wii's address first, e.g.: export WIILOAD=tcp:192.168.1.50"; \
		exit 1; \
	fi
	@host=$${WIILOAD#tcp:}; host=$${host%%:*}; \
	if timeout 3 bash -c "exec 3<>/dev/tcp/$$host/4299" 2>/dev/null; then \
		echo "The Homebrew Channel at $$host is listening: make run will send the build."; \
	else \
		echo "No answer from $$host on port 4299: is the Homebrew Channel open on its main"; \
		echo "screen, and is the PC on the Wii's network? (ping -c 3 $$host)"; \
		exit 1; \
	fi

# PREV=1: the run before the last (each start-up moves guar.log to guar.prev.log).
SDLOG := $(SD)/guar/logs/$(if $(PREV),guar.prev.log,guar.log)
sdlog:
	@if [ -f "$(SDLOG)" ]; then cat "$(SDLOG)"; \
	else echo "No log at $(SDLOG). Is the card mounted, and has this build run on the Wii?"; \
	exit 1; fi
	@if [ -z "$(PREV)" ] && [ -f "$(SD)/guar/logs/guar.prev.log" ]; then \
	echo "(The run before this one: make sdlog PREV=1)"; fi
	@python3 tools/converter/shots.py "$(SD)/guar" shots

format: $(TOOLS)/.installed
	$(CLANG_FORMAT) -i $(C_SOURCES)
	$(RUFF) format tools tests/game tests/realgame
	$(RUFF) check --fix tools tests/game tests/realgame

format-check: $(TOOLS)/.installed
	$(CLANG_FORMAT) --dry-run -Werror $(C_SOURCES)
	$(RUFF) format --check tools tests/game tests/realgame
	$(RUFF) check tools tests/game tests/realgame
