# Top-level build for DOOM 3D. Run inside the Nix shell: nix-shell --run make
# linuxdoom-1.10/Makefile is id's original (X11/OSS) build and is kept for reference only.

CC      ?= cc
BUILD   ?= build
TARGET  := $(BUILD)/doom3d

# The 1997 X11 video, OSS sound and UDP network layers are replaced by src/platform/
# (tasks 01.4 and 01.5), so they are not built.
VANILLA_EXCLUDE := i_video.c i_sound.c i_net.c
VANILLA_SRCS := $(filter-out $(addprefix linuxdoom-1.10/,$(VANILLA_EXCLUDE)), \
                  $(wildcard linuxdoom-1.10/*.c))
NEW_SRCS     := $(shell find src -name '*.c' 2>/dev/null)
SRCS := $(VANILLA_SRCS) $(NEW_SRCS)
OBJS := $(SRCS:%.c=$(BUILD)/%.o)

PKGS     := sdl3 glesv2
CPPFLAGS += -DNORMALUNIX -DLINUX -Ilinuxdoom-1.10 -Isrc $(shell pkg-config --cflags $(PKGS))
OPTFLAGS ?= -O2 -g
# -fwrapv: fixed-point math relies on signed overflow wrapping.
# -fno-strict-aliasing: the engine type-puns through pointers (lumps, zone blocks).
CFLAGS   += $(OPTFLAGS) -std=gnu11 -pthread -fwrapv -fno-strict-aliasing -MMD -MP
WARN_NEW     := -Wall -Wextra
# Vanilla code gets fewer warnings; enough to catch real porting bugs without drowning them.
WARN_VANILLA := -Wall -Wno-unused -Wno-parentheses -Wno-misleading-indentation \
                -Wpointer-to-int-cast -Wint-to-pointer-cast
LDFLAGS  += -pthread
LDLIBS   += $(shell pkg-config --libs $(PKGS)) -lm

SANITIZE := -fsanitize=address,undefined -fno-omit-frame-pointer

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/linuxdoom-1.10/%.o: linuxdoom-1.10/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_VANILLA) -c -o $@ $<

$(BUILD)/src/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_NEW) -c -o $@ $<

# Separate object directory so sanitizer and release objects never mix.
debug:
	$(MAKE) BUILD=build/debug OPTFLAGS="-O0 -g $(SANITIZE)" LDFLAGS="$(SANITIZE)"

# Filled in by task 01.6 (demo regression tests).
test:
	@echo "make test: not implemented yet (task 01.6)" >&2; exit 1

clean:
	rm -rf build

.PHONY: all debug test clean

-include $(OBJS:.o=.d)
