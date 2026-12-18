# Top-level build for DOOM 3D. README.md lists what it needs; with Nix: nix-shell --run make
# linuxdoom-1.10/Makefile is id's original (X11/OSS) build and is kept for reference only.

CC      ?= cc
BUILD   ?= build
TARGET  := $(BUILD)/doom-3d

# The 1997 platform layer (X11 video, OSS sound, UDP network, Unix system) is replaced by
# src/platform/, so it is not built.
VANILLA_EXCLUDE := i_video.c i_sound.c i_net.c i_system.c
VANILLA_SRCS := $(filter-out $(addprefix linuxdoom-1.10/,$(VANILLA_EXCLUDE)), \
                  $(wildcard linuxdoom-1.10/*.c))
NEW_SRCS     := $(shell find src -name '*.c' 2>/dev/null)
SRCS := $(VANILLA_SRCS) $(NEW_SRCS)
OBJS := $(SRCS:%.c=$(BUILD)/%.o)

PKGS     := sdl3 glesv2 stb
CPPFLAGS += -DNORMALUNIX -DLINUX -Ilinuxdoom-1.10 -Isrc $(shell pkg-config --cflags $(PKGS))
OPTFLAGS ?= -O2 -g
# -fwrapv: fixed-point math relies on signed overflow wrapping.
# -fno-strict-aliasing: the engine type-puns through pointers (lumps, zone blocks).
CFLAGS   += $(OPTFLAGS) -std=gnu11 -pthread -fwrapv -fno-strict-aliasing -MMD -MP
WARN_NEW     := -Wall -Wextra
# Vanilla code gets fewer warnings; enough to catch real porting bugs without drowning them.
# The second line turns off kinds that only gave false alarms or missing read checks in id's code.
WARN_VANILLA := -Wall -Wno-unused -Wno-parentheses -Wno-misleading-indentation \
                -Wno-maybe-uninitialized -Wno-unused-result -Wno-format-overflow -Wno-dangling-pointer -Wno-pointer-sign \
                -Wpointer-to-int-cast -Wint-to-pointer-cast
LDFLAGS  += -pthread
LDLIBS   += $(shell pkg-config --libs $(PKGS)) -lm

# No alignment checks: lumps are read as structs at any offset, which is fine on x86.
SANITIZE := -fsanitize=address,undefined -fno-sanitize=alignment -fno-omit-frame-pointer

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/linuxdoom-1.10/%.o: linuxdoom-1.10/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_VANILLA) -c -o $@ $<

# Third-party code: not ours to fix, so no warnings.
$(BUILD)/src/stb_impl.o $(BUILD)/src/music/nuked-opl3/opl3.o: WARN_NEW := -w

$(BUILD)/src/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_NEW) -c -o $@ $<

# Separate object directory so sanitizer and release objects never mix. -Og rather than -O0:
# the Nix compiler wrapper enables _FORTIFY_SOURCE, which warns without optimization.
debug:
	$(MAKE) BUILD=build/debug OPTFLAGS="-Og -g $(SANITIZE)" LDFLAGS="$(SANITIZE)"

# Demo regression test: the IWAD demos must end in exactly the recorded game state.
test: $(TARGET)
	tests/run-demos.sh $(TARGET)

clean:
	rm -rf build

.PHONY: all debug test clean

-include $(OBJS:.o=.d)
