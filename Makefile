# Top-level build for DOOM 3D. Run inside the Nix shell: nix-shell --run make
# linuxdoom-1.10/Makefile is id's original (X11/OSS) build and is kept for reference only.

CC      ?= cc
BUILD   ?= build
TARGET  := $(BUILD)/doom3d

# The 1997 platform layer (X11 video, OSS sound, UDP network, Unix system) is replaced by
# src/platform/, so it is not built.
VANILLA_EXCLUDE := i_video.c i_sound.c i_net.c i_system.c
VANILLA_SRCS := $(filter-out $(addprefix linuxdoom-1.10/,$(VANILLA_EXCLUDE)), \
                  $(wildcard linuxdoom-1.10/*.c))
NEW_SRCS     := $(shell find src -name '*.c' 2>/dev/null)
SRCS := $(VANILLA_SRCS) $(NEW_SRCS)
OBJS := $(SRCS:%.c=$(BUILD)/%.o)

PKGS     := sdl3 glesv2 stb
CPPFLAGS += -DNORMALUNIX -DLINUX -Ilinuxdoom-1.10 -Isrc -Ithird_party/cgltf -Ithird_party/nuked-opl3 $(shell pkg-config --cflags $(PKGS))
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

# No alignment checks: lumps are read as structs at any offset, which is fine on x86.
SANITIZE := -fsanitize=address,undefined -fno-sanitize=alignment -fno-omit-frame-pointer

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/linuxdoom-1.10/%.o: linuxdoom-1.10/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_VANILLA) -c -o $@ $<

# Third-party single-header implementations: not our code, so no warnings.
$(BUILD)/src/third_party_impl.o: src/third_party_impl.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -w -c -o $@ $<

$(BUILD)/src/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_NEW) -c -o $@ $<

# Separate object directory so sanitizer and release objects never mix. -Og rather than -O0:
# the Nix compiler wrapper enables _FORTIFY_SOURCE, which warns without optimization.
debug:
	$(MAKE) BUILD=build/debug OPTFLAGS="-Og -g $(SANITIZE)" LDFLAGS="$(SANITIZE)"

# Standalone check of src/xr on the glasses, without DOOM.
XR_OBJS := $(filter $(BUILD)/src/xr/%,$(OBJS)) $(BUILD)/src/third_party_impl.o
xr-test: $(BUILD)/xr_test

$(BUILD)/xr_test: $(BUILD)/tools/xr_test.o $(XR_OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Checks the generated GLB models (task 05.3): build/glb_check cache/models/*/*.glb
glb-check: $(BUILD)/glb_check

$(BUILD)/glb_check: $(BUILD)/tools/glb_check.o $(BUILD)/src/third_party_impl.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

# Renders a song to WAV through the OPL player (task 06.1): build/mus_render WAD LUMP out.wav [s]
mus-render: $(BUILD)/mus_render

$(BUILD)/mus_render: $(BUILD)/tools/mus_render.o $(BUILD)/src/music/opl_music.o $(BUILD)/src/third_party_impl.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

# Screenshot comparison of the two renderers (tools/compare-renderers.sh).
compare: $(BUILD)/compare

$(BUILD)/compare: $(BUILD)/tools/compare.o $(BUILD)/src/third_party_impl.o
	$(CC) $(LDFLAGS) -o $@ $^ -lm

$(BUILD)/tools/%.o: tools/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN_NEW) -c -o $@ $<

# Demo regression test: the IWAD demos must end in exactly the recorded game state.
test: $(TARGET)
	tests/run-demos.sh $(TARGET)

clean:
	rm -rf build

.PHONY: all debug test clean xr-test compare glb-check mus-render

-include $(OBJS:.o=.d)
