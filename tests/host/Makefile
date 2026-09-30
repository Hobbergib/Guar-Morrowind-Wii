# Host-side unit tests for engine code that doesn't depend on libogc.
# Runs on a PC with any C compiler:  make -C tests/host
CC      ?= cc
CFLAGS  := -std=gnu11 -O1 -g -Wall -Wextra -Werror -iquote ../../include
ROOT    := ../..
OUT     := build

TESTS   := test_swing

.PHONY: all clean
all: $(addprefix $(OUT)/,$(TESTS))
	@for t in $^; do echo "== $$t"; ./$$t || exit 1; done

$(OUT)/test_swing: test_swing.c $(ROOT)/source/input/swing.c $(ROOT)/include/input/swing.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ test_swing.c $(ROOT)/source/input/swing.c -lm

clean:
	rm -rf $(OUT)
