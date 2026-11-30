# Akeno Gaming Hub - native app, Linux host build (the PS5 build is ps5/build.sh).
# SPDX-License-Identifier: GPL-3.0-or-later

CXX ?= clang++
CC ?= clang
BUILD ?= build/host
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS := $(shell pkg-config --libs sdl2)
CURL_LIBS := $(shell pkg-config --libs libcurl)
WARN := -Wall -Wextra -Wno-missing-field-initializers
INCLUDES := -Isrc -Ithird_party/yyjson -Ithird_party/monocypher -Ithird_party/miniz -Ithird_party/picosha2 \
	-Ithird_party/stb -Ithird_party/qrcodegen
CXXFLAGS ?= -O2 -g
CFLAGS ?= -O2 -g
# The integrated RPG Maker 2000/2003 runtime (EasyRPG Player), built by tools/easyrpg.sh.
# EASYRPG=0 builds the hub without it.
EASYRPG ?= 1
EASYRPG_LIB := build/easyrpg/host/libakeno-easyrpg.a
ifeq ($(EASYRPG),1)
RUNTIME_FLAGS := -DAKENO_WITH_EASYRPG=1
RUNTIME_LIBS := $(EASYRPG_LIB) $(shell pkg-config --libs pixman-1 libpng zlib)
endif
# The Windows runtime runs Wine's PS5 side on the console (ps5/build.sh). WINE=1 makes the
# host build start Windows programs with the system's own wine instead (a test path only).
WINE ?= 0
ifeq ($(WINE),1)
RUNTIME_FLAGS += -DAKENO_WITH_WINE=1
endif
# ---- Linux x86-64 runtime (src/play/linux, built by tools/linux-runtime.sh). LINUX=0 builds the hub without it.
LINUX ?= 1
LINUX_LIB := build/linux/host/libakeno-linux.a
LINUX_INPUTS := tools/linux-runtime.sh $(wildcard src/play/linux/*.c src/play/linux/*.h src/play/linux/loader/src/*.c src/play/linux/loader/include/*.h)
ifeq ($(LINUX),1)
RUNTIME_FLAGS += -DAKENO_WITH_LINUX=1 -DAKENO_LINUX_SDL2=1 -Isrc/play/linux -Isrc/play/linux/loader/include \
	-DAKENO_LINUX_CXX_DIR='"$(CURDIR)/build/linux/host/lib"'
RUNTIME_LIBS += $(LINUX_LIB) -lz -lm
endif
# ---- end Linux runtime
# ---- GL foundation (tools/opengl.sh) and RPG Maker XP/VX/VX Ace (tools/mkxpz.sh). GL=1 adds the
# "OpenGL-Test" diagnostic (system OpenGL on the host); MKXPZ=1 plays RGSS games with the host
# mkxp-z build from tools/mkxpz.sh (a test path, as WINE=1 is for Windows programs).
GL ?= 0
ifeq ($(GL),1)
RUNTIME_FLAGS += -DAKENO_WITH_GL=1
endif
MKXPZ ?= 0
ifeq ($(MKXPZ),1)
RUNTIME_FLAGS += -DAKENO_WITH_MKXPZ=1 -DAKENO_MKXPZ_BIN='"$(CURDIR)/build/mkxpz/host/bin/mkxp-z"'
endif
# ---- end GL / mkxp-z
# ---- LÖVE (tools/love.sh) and Ren'Py (tools/renpy.sh): host test paths, as MKXPZ=1. LOVE=1 plays LÖVE games with
# the host LÖVE 11.5 build, RENPY=1 Ren'Py 8 games with the pinned Ren'Py 8.5 and CPython 3.12.12.
LOVE ?= 0
ifeq ($(LOVE),1)
RUNTIME_FLAGS += -DAKENO_WITH_LOVE=1 -DAKENO_LOVE_BIN='"$(CURDIR)/build/love/host/bin/love"'
endif
RENPY ?= 0
ifeq ($(RENPY),1)
RUNTIME_FLAGS += -DAKENO_WITH_RENPY=1 -DAKENO_RENPY_PYTHON='"$(CURDIR)/build/renpy/host/venv/bin/python"' \
	-DAKENO_RENPY_MAIN='"$(CURDIR)/build/renpy/src/renpy/renpy.py"'
endif
# --- Ren'Py 7 (tools/renpy7.sh host): RENPY7=1 plays Ren'Py 6.99/7 games with Ren'Py 7.8.7 on CPython 2.7.18 ---
RENPY7 ?= 0
ifeq ($(RENPY7),1)
RUNTIME_FLAGS += -DAKENO_WITH_RENPY7=1 -DAKENO_RENPY7_BIN='"$(CURDIR)/build/renpy7/host/akeno-renpy7"' \
	-DAKENO_RENPY7_ENGINE='"$(CURDIR)/build/renpy7/host/engine/renpy7"'
endif
# --- end Ren'Py 7
# ---- end LÖVE / Ren'Py
# ---- Java runtime (src/play/java_backend.cpp). JAVA=1: host test path, the JDK of this PC through
# dlopen(libjvm.so); `make java-test` builds it into build/host-java and plays test JARs.
JAVA ?= 0
JAVA_HOME_DIR ?= $(shell dirname "$$(dirname "$$(readlink -f "$$(command -v javac)")")" 2>/dev/null)
ifeq ($(JAVA),1)
RUNTIME_FLAGS += -DAKENO_WITH_JAVA=1 -I$(JAVA_HOME_DIR)/include -I$(JAVA_HOME_DIR)/include/linux \
	-DAKENO_JAVA_HOME_DEFAULT='"$(JAVA_HOME_DIR)"'
RUNTIME_LIBS += -ldl
endif
# ---- end Java runtime
# ---- HTML5 runtime (src/play/html5, QuickJS-ng from tools/quickjs.sh). HTML5=0 builds the hub without it.
HTML5 ?= 1
QUICKJS_LIB := build/quickjs/host/libakeno-quickjs.a
HTML5_SOURCES := src/play/html5/canvas2d.cpp src/play/html5/web_page.cpp src/play/html5/audio_mixer.cpp
ifeq ($(HTML5),1)
RUNTIME_FLAGS += -DAKENO_WITH_HTML5=1
RUNTIME_LIBS += $(QUICKJS_LIB) -lm
endif
# ---- end HTML5 runtime
ALL_CXXFLAGS := -std=c++20 -fno-exceptions -fno-rtti $(WARN) $(INCLUDES) $(SDL_CFLAGS) -DAKENO_HOST=1 -DAKENO_ASSET_DIR='"$(CURDIR)/assets"' $(RUNTIME_FLAGS) $(CXXFLAGS)
ALL_CFLAGS := -std=c11 $(INCLUDES) -DMINIZ_NO_TIME -D_DEFAULT_SOURCE $(CFLAGS)

CORE_SOURCES := $(wildcard src/core/*.cpp src/net/*.cpp src/stores/*.cpp src/install/*.cpp src/runtime/*.cpp) \
	src/play/library.cpp src/play/arguments.cpp src/play/components.cpp src/play/wine_launch.cpp src/play/wine_prefix.cpp src/play/wine_setup.cpp \
	src/play/rpgmaker.cpp src/play/guard.cpp src/play/tiles.cpp src/play/host/host_core.cpp \
	src/platform/host.cpp src/platform/host_http.cpp src/platform/elevation/elevation.cpp
UI_SOURCES := $(wildcard src/ui/*.cpp) src/main.cpp src/play/play.cpp src/play/heartbeat.cpp src/play/easyrpg_backend.cpp \
	src/play/windows_backend.cpp src/play/linux_backend.cpp src/play/gl_test.cpp src/play/mkxpz_backend.cpp \
	src/play/java_backend.cpp src/play/host/host_sdl.cpp src/play/love_backend.cpp src/play/renpy_backend.cpp $(if $(filter 1,$(HTML5)),$(HTML5_SOURCES) src/play/html5/html5_backend.cpp)
THIRD_PARTY := third_party/yyjson/yyjson.c third_party/monocypher/monocypher.c \
	third_party/monocypher/monocypher-ed25519.c third_party/miniz/miniz.c third_party/miniz/miniz_tdef.c \
	third_party/miniz/miniz_tinfl.c third_party/miniz/miniz_zip.c third_party/qrcodegen/qrcodegen.c

obj = $(patsubst %,$(BUILD)/obj/%.o,$(1))
CORE_OBJECTS := $(call obj,$(CORE_SOURCES)) $(call obj,$(THIRD_PARTY))
UI_OBJECTS := $(call obj,$(UI_SOURCES))

.PHONY: all test app clean screenshots linux-test easyrpg-check
all: app

app: $(BUILD)/akeno

$(BUILD)/akeno: $(CORE_OBJECTS) $(UI_OBJECTS) $(if $(filter 1,$(EASYRPG)),$(EASYRPG_LIB)) $(if $(filter 1,$(LINUX)),$(LINUX_LIB)) $(if $(filter 1,$(HTML5)),$(QUICKJS_LIB))
	$(CXX) $(CORE_OBJECTS) $(UI_OBJECTS) $(RUNTIME_LIBS) $(SDL_LIBS) $(CURL_LIBS) -pthread -o $@

$(EASYRPG_LIB): tools/easyrpg.sh $(wildcard src/play/easyrpg/*)
	bash tools/easyrpg.sh host

# ---- EasyRPG host checks: OGG/MP3 decodes, code pages, DualSense layout (tests/easyrpg_check.cpp)
easyrpg-check: $(EASYRPG_LIB)
	bash tools/easyrpg.sh check

$(LINUX_LIB): $(LINUX_INPUTS)
	bash tools/linux-runtime.sh host

# Real Linux programs (C with pthreads/files/dlopen, C++ with a bundled libstdc++) through the runtime on this PC.
linux-test: $(LINUX_LIB)
	bash tests/linux/run.sh

$(BUILD)/akeno-tests: $(CORE_OBJECTS) $(call obj,tests/core_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@

test: $(BUILD)/akeno-tests
	$(BUILD)/akeno-tests

# --- host layer (src/play/host): its own unit tests, `make host-test` ---
.PHONY: host-test
$(BUILD)/akeno-host-tests: $(CORE_OBJECTS) $(call obj,tests/host_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
host-test: $(BUILD)/akeno-host-tests
	$(BUILD)/akeno-host-tests
# --- end host layer

$(BUILD)/obj/tests/core_tests.cpp.o: ALL_CXXFLAGS += -DAKENO_FIXTURES='"$(CURDIR)/tests/fixtures"'

$(BUILD)/obj/%.cpp.o: %.cpp
	@mkdir -p $(@D)
	$(CXX) $(ALL_CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/obj/%.c.o: %.c
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)

$(BUILD)/akeno-probe: $(CORE_OBJECTS) $(call obj,tests/live_probe.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@

probe: $(BUILD)/akeno-probe
	$(BUILD)/akeno-probe $(PROBE_TITLES)

# Akeno's Wine launch against Prospero Win's own parser and argument splitter at the pinned
# release (fetched by tools/wine.sh): the profile Akeno writes is the one the console reads.
WINE_SRC := build/wine/src/prospero-win
WINE_PORTABLE := src/pw_result.c src/pw_wine_launch.c src/pw_app_profile.c src/pw_game_profile.c
.PHONY: wine-check
wine-check: $(CORE_OBJECTS)
	bash tools/wine.sh fetch
	@mkdir -p $(BUILD)/wine-check
	for f in $(WINE_PORTABLE); do $(CC) -std=c11 -O2 -Wall -I$(WINE_SRC)/include -I$(WINE_SRC)/src \
		-c $(WINE_SRC)/$$f -o $(BUILD)/wine-check/$$(basename $$f).o || exit 1; done
	$(CXX) $(ALL_CXXFLAGS) -I$(WINE_SRC)/include -I$(WINE_SRC)/src tests/wine_check.cpp $(CORE_OBJECTS) \
		$(BUILD)/wine-check/*.o $(CURL_LIBS) -pthread -o $(BUILD)/akeno-wine-check
	$(BUILD)/akeno-wine-check

# ---- Java runtime tests: unit tests run with `make test`; java-test plays real JARs with the host JDK.
.PHONY: java-unit java-test
$(BUILD)/akeno-java-tests: $(CORE_OBJECTS) $(call obj,tests/java_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
java-unit: $(BUILD)/akeno-java-tests
	$(BUILD)/akeno-java-tests
$(BUILD)/akeno-html5-tests: $(CORE_OBJECTS) $(call obj,tests/html5_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
html5-unit: $(BUILD)/akeno-html5-tests
	$(BUILD)/akeno-html5-tests
.PHONY: html5-unit
test: java-unit html5-unit
java-test:
	$(MAKE) JAVA=1 BUILD=build/host-java app
	bash tests/java/run.sh $(CURDIR)/build/host-java/akeno
# ---- end Java runtime tests
# ---- HTML5 page tests (Canvas 2D, browser environment, the MDN Breakout game headless)
$(QUICKJS_LIB): tools/quickjs.sh
	bash tools/quickjs.sh host
$(BUILD)/obj/src/play/html5/%.cpp.o: ALL_CXXFLAGS += -Ibuild/quickjs/src
$(BUILD)/obj/src/play/html5/web_page.cpp.o: | $(QUICKJS_LIB)
$(BUILD)/obj/tests/html5_page_tests.cpp.o: ALL_CXXFLAGS += -DAKENO_FIXTURES='"$(CURDIR)/tests/fixtures"'
$(BUILD)/akeno-html5-page-tests: $(CORE_OBJECTS) $(call obj,$(HTML5_SOURCES) tests/html5_page_tests.cpp) $(QUICKJS_LIB)
	$(CXX) $^ $(CURL_LIBS) -lm -pthread -o $@
.PHONY: html5-page
html5-page: $(BUILD)/akeno-html5-page-tests
	$(BUILD)/akeno-html5-page-tests
ifeq ($(HTML5),1)
test: html5-page
endif
# ---- end HTML5 page tests
# ---- itch.io store tests (tests/itch_tests.cpp)
$(BUILD)/akeno-itch-tests: $(CORE_OBJECTS) $(call obj,tests/itch_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
itch-unit: $(BUILD)/akeno-itch-tests
	$(BUILD)/akeno-itch-tests
.PHONY: itch-unit
test: itch-unit
# ---- end itch.io store tests
# ---- Akeno catalog tests (tests/catalog_tests.cpp): bundled catalog, itch/GitHub-archive routes
$(BUILD)/akeno-catalog-tests: $(CORE_OBJECTS) $(call obj,tests/catalog_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
catalog-unit: $(BUILD)/akeno-catalog-tests
	$(BUILD)/akeno-catalog-tests
.PHONY: catalog-unit
test: catalog-unit
# ---- end Akeno catalog tests
# ---- stability tests (tests/stability_tests.cpp): crash guard, runtime switches, tiles, image fetch, own-dump imports
$(BUILD)/akeno-stability-tests: $(CORE_OBJECTS) $(call obj,tests/stability_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
stability-unit: $(BUILD)/akeno-stability-tests
	$(BUILD)/akeno-stability-tests
.PHONY: stability-unit
test: stability-unit
# PS5 title: lstat()/access() fall back to stat() when the sandbox refuses them (../ps5/runtime/sandbox.c)
$(BUILD)/akeno-sandbox-check: tests/sandbox_check.c ../ps5/runtime/sandbox.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -O1 -Wall -Wextra $^ -o $@
sandbox-unit: $(BUILD)/akeno-sandbox-check
	$(BUILD)/akeno-sandbox-check
.PHONY: sandbox-unit
test: sandbox-unit
# ---- end stability tests
# ---- PokeMMO tests (tests/pokemmo_tests.cpp): consent gate, own client zip, ROM identification and import
$(BUILD)/akeno-pokemmo-tests: $(CORE_OBJECTS) $(call obj,tests/pokemmo_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
pokemmo-unit: $(BUILD)/akeno-pokemmo-tests
	$(BUILD)/akeno-pokemmo-tests
.PHONY: pokemmo-unit
test: pokemmo-unit
# ---- end PokeMMO tests

# ---- Windows runtime unit tests (prefix builder, installers, settings): part of `make test`.
# AKENO_WINE_RUNTIME=<unpacked component> also builds a prefix from Wine's real modules.
.PHONY: wine-unit
$(BUILD)/akeno-wine-tests: $(CORE_OBJECTS) $(call obj,tests/wine_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
$(BUILD)/obj/tests/wine_tests.cpp.o: ALL_CXXFLAGS += -DAKENO_ASSETS='"$(CURDIR)/assets"'
wine-unit: $(BUILD)/akeno-wine-tests
	$(BUILD)/akeno-wine-tests
test: wine-unit
# ---- end Windows runtime unit tests

# ---- LÖVE / Ren'Py / Godot / .NET: detection unit tests (part of `make test`); love-test and renpy-test play
# real games through akeno --play on this PC (tools/love.sh host, tools/renpy.sh host first).
.PHONY: engines-unit love-test renpy-test
$(BUILD)/akeno-engines-tests: $(CORE_OBJECTS) $(call obj,tests/engines_tests.cpp)
	$(CXX) $^ $(CURL_LIBS) -pthread -o $@
engines-unit: $(BUILD)/akeno-engines-tests
	$(BUILD)/akeno-engines-tests
test: engines-unit
love-test:
	$(MAKE) LOVE=1 BUILD=build/host-love app
	bash tests/love/run.sh $(CURDIR)/build/host-love/akeno
renpy-test:
	$(MAKE) RENPY=1 BUILD=build/host-renpy app
	bash tests/renpy/run.sh $(CURDIR)/build/host-renpy/akeno
.PHONY: renpy7-test renpy7-unit
renpy7-test: # Ren'Py 7 host path (tools/renpy7.sh host first)
	$(MAKE) RENPY7=1 BUILD=build/host-renpy7 app
	bash tests/renpy7/run.sh $(CURDIR)/build/host-renpy7/akeno
renpy7-unit: # detection/version selection with the Ren'Py 7 runtime built in
	$(MAKE) RENPY7=1 BUILD=build/host-renpy7 engines-unit
# ---- end LÖVE / Ren'Py / Godot / .NET
