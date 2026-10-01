#---------------------------------------------------------------------------------
# guar - Wii engine build (devkitPPC + libogc)
#
#   make doctor     check that everything needed is installed (see README.md)
#   make test       run the converter and host-side tests
#   make format     format C (clang-format) and Python (ruff) code
#   make            build guar.dol
#   make clean      remove build output
#   make dolphin    build and launch in Dolphin (override with DOLPHIN=...)
#   make run        build and send to the Homebrew Channel over Wi-Fi (needs WIILOAD)
#   make package    build dist/apps/guar/ ready to copy to an SD card
#---------------------------------------------------------------------------------
.SUFFIXES:

# The command that starts Dolphin. For the Flatpak build use:
#   make dolphin DOLPHIN="flatpak run org.DolphinEmu.dolphin-emu"
DOLPHIN ?= dolphin-emu

# These goals work without devkitPro. When only they are requested, the Wii
# build setup below is skipped entirely. They are defined at the bottom of
# the file so none of them becomes the default goal.
NO_TOOLCHAIN_GOALS := doctor test format format-check
ifneq ($(MAKECMDGOALS),)
ifeq ($(filter-out $(NO_TOOLCHAIN_GOALS),$(MAKECMDGOALS)),)
SKIP_WII_BUILD := 1
endif
endif

ifndef SKIP_WII_BUILD

ifeq ($(strip $(DEVKITPRO)),)
$(error DEVKITPRO is not set. Install devkitPro (see "Setup" in README.md), then log out and back in, or run: source /etc/profile.d/devkit-env.sh)
endif
ifeq ($(strip $(DEVKITPPC)),)
$(error DEVKITPPC is not set. Install devkitPro (see "Setup" in README.md), then log out and back in, or run: source /etc/profile.d/devkit-env.sh)
endif

include $(DEVKITPPC)/wii_rules

#---------------------------------------------------------------------------------
# Project layout
# Note: object files are flattened into build/, so every .c file needs a
# unique name even across subfolders.
#---------------------------------------------------------------------------------
TARGET    := guar
BUILD     := build
SOURCES   := source source/core source/gfx source/input
DATA      := data
INCLUDES  := include

#---------------------------------------------------------------------------------
# Compiler and linker flags
#---------------------------------------------------------------------------------
CFLAGS    = -g -O2 -Wall -Wextra -std=gnu11 $(MACHDEP) $(INCLUDE)
CXXFLAGS  = $(CFLAGS)
LDFLAGS   = -g $(MACHDEP) -Wl,-Map,$(notdir $@).map

LIBS      := -lwiikeyboard -lfat -lwiiuse -lbte -logc -lm
LIBDIRS   :=

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT   := $(CURDIR)/$(TARGET)
export VPATH    := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
                   $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR  := $(CURDIR)/$(BUILD)

CFILES    := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES  := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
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

.PHONY: $(BUILD) clean run dolphin package

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).dol dist

run: $(BUILD)
	@if [ -z "$$WIILOAD" ]; then \
		echo "Set WIILOAD to your Wii's address first, e.g.: export WIILOAD=tcp:192.168.1.50"; \
		exit 1; \
	fi
	wiiload $(OUTPUT).dol

dolphin: $(BUILD)
	$(DOLPHIN) -e $(OUTPUT).dol

package: $(BUILD)
	@mkdir -p dist/apps/$(TARGET)
	@cp $(OUTPUT).dol dist/apps/$(TARGET)/boot.dol
	@cp hbc/meta.xml dist/apps/$(TARGET)/meta.xml
	@if [ -f hbc/icon.png ]; then cp hbc/icon.png dist/apps/$(TARGET)/icon.png; fi
	@echo packaged to dist/apps/$(TARGET)

#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------

DEPENDS := $(OFILES:.o=.d)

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
C_SOURCES = $(shell git ls-files --cached --others --exclude-standard '*.c' '*.h')

# Formatters are pinned so every contributor gets identical output. They're
# installed into a private virtualenv (.tools/) on first use.
TOOLS        := .tools
CLANG_FORMAT := $(TOOLS)/bin/clang-format
RUFF         := $(TOOLS)/bin/ruff

$(TOOLS)/.installed: tools/requirements-dev.txt
	python3 -m venv $(TOOLS)
	$(TOOLS)/bin/pip install --quiet --requirement tools/requirements-dev.txt
	@touch $@

.PHONY: doctor test format format-check
doctor:
	@sh tools/doctor.sh

test:
	python3 -m unittest discover -s tools/converter/tests
	$(MAKE) --no-print-directory -C tests/host

format: $(TOOLS)/.installed
	$(CLANG_FORMAT) -i $(C_SOURCES)
	$(RUFF) format tools
	$(RUFF) check --fix tools

format-check: $(TOOLS)/.installed
	$(CLANG_FORMAT) --dry-run -Werror $(C_SOURCES)
	$(RUFF) format --check tools
	$(RUFF) check tools
