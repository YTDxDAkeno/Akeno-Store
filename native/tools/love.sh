#!/usr/bin/env bash
# Akeno Gaming Hub - Lua runtime: LÖVE 11.5 (zlib licence) on SDL2 + OpenGL.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/love.sh fetch   pinned sources into native/build/love/src
#   native/tools/love.sh host    LÖVE for the Linux host (native/build/love/host/bin/love; system SDL2,
#                                OpenAL, FreeType, LuaJIT, libmodplug, Vorbis, Theora, zlib, mpg123)
#   native/tools/love.sh test    runs the self-made test game (native/tests/love) through akeno --play
#                                under Xvfb
#   native/tools/love.sh ps5-luajit  LuaJIT 2.1 (MIT, interpreter only) statically for x86_64-sie-ps5
#
# On the PS5 LÖVE needs Akeno's SDL with the GL driver from ps5-opengl (docs/runtimes/opengl.md) and
# runs LuaJIT as interpreter only (no writable+executable memory for a JIT in a title);
# see docs/runtimes/love.md.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
repo=$(cd "$native/.." && pwd)
root="$native/build/love"
src="$root/src"
jobs=${BUILD_JOBS:-2}

# name url ref commit
pins=(
    "love https://github.com/love2d/love 11.5 6eb8d546736d5915a8b5af30b2cf33456dfdcb1a"
    "luajit https://github.com/LuaJIT/LuaJIT v2.1 b82d612fe6d4d9901e63cb9fb9d7ddd201b03180"
)

fetch_one() {
    local name=$1 url=$2 ref=$3 commit=$4
    [[ -f $src/$name/.akeno-$commit ]] && return 0
    rm -rf "$src/$name"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$ref" "$url" "$src/$name"
    local got
    got=$(git -C "$src/$name" rev-parse HEAD)
    [[ $got == "$commit" ]] || { echo "$name: $ref is $got, pinned $commit" >&2; exit 1; }
    touch "$src/$name/.akeno-$commit"
    echo "  $name $ref ($commit)"
}

fetch() {
    mkdir -p "$src"
    local pin
    for pin in "${pins[@]}"; do
        # shellcheck disable=SC2086
        fetch_one $pin
    done
}

build_host() {
    local prefix="$root/host"
    mkdir -p "$prefix/bin"
    for module in sdl2 openal freetype2 luajit libmodplug vorbisfile theoradec zlib libmpg123; do
        pkg-config --exists "$module" || { echo "missing host package for $module (see docs/runtimes/love.md)" >&2; exit 1; }
    done
    local build="$root/build-host"
    [[ -f $build/build.ninja ]] || cmake -S "$src/love" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        >"$root/host-configure.log" || { tail -30 "$root/host-configure.log"; exit 1; }
    ninja -C "$build" -j"$jobs" >"$root/host-build.log" || { grep -m5 -B2 -A8 "error" "$root/host-build.log"; exit 1; }
    cp "$build/love" "$prefix/bin/love"
    # bin/love finds libliblove.so in the build folder through its RUNPATH.
    echo "love: $prefix/bin/love"
}

# ---- PS5 stage 1: LuaJIT 2.1 as a static library for x86_64-sie-ps5. LuaJIT knows the console itself
# (__PROSPERO__ -> LJ_TARGET_PS5, LJ_TARGET_CONSOLE): no JIT (LJ_OS_NOJIT; a title gets no writable+executable
# memory), so the assembler interpreter runs. Flags as LuaJIT's own src/ps5build.bat: FFI off (callbacks need
# generated code), system malloc, no unwinder. Then a link + module check of an embedding test program.
build_ps5_luajit() {
    local out="$root/ps5" cc="$repo/ps5/tools/ps5-cc"
    [[ -x $cc ]] || { echo "ps5/tools/ps5-cc missing" >&2; exit 1; }
    mkdir -p "$out/include" "$out/lib"
    rm -rf "$out/luajit" && cp -a "$src/luajit" "$out/luajit"
    # XCFLAGS reaches buildvm (build host) too, which must see the same features as the target (no JIT, no FFI).
    make -C "$out/luajit/src" -j"$jobs" libluajit.a HOST_CC="gcc" CC="$cc" TARGET_SYS=Other BUILDMODE=static \
        TARGET_AR="llvm-ar-18 rcus" TARGET_STRIP=true \
        XCFLAGS="-DLUAJIT_DISABLE_JIT -DLUAJIT_DISABLE_FFI -DLUAJIT_NO_UNWIND -DLUAJIT_USE_SYSMALLOC" \
        >"$out/luajit-build.log" 2>&1 || { grep -m10 -B2 -A6 "error" "$out/luajit-build.log"; exit 1; }
    cp "$out/luajit/src/libluajit.a" "$out/lib/libluajit-5.1.a"
    cp "$out/luajit/src"/{lua.h,luaconf.h,lualib.h,lauxlib.h,lua.hpp,luajit.h} "$out/include/"
    "$cc" -O2 -I"$out/include" -c "$native/tests/love/luajit_ps5_link.c" -o "$out/luajit_ps5_link.o"
    "$repo/ps5/tools/ps5-link" "$out/luajit_ps5_link.o" "$out/lib/libluajit-5.1.a" -o "$out/luajit_ps5_link.elf" \
        >"$out/luajit-link.log" 2>&1 || { tail -30 "$out/luajit-link.log"; exit 1; }
    python3 -I "$repo/ps5/tools/check-module.py" "$out/luajit_ps5_link.elf"
    echo "LuaJIT (PS5): $out/lib/libluajit-5.1.a (links: $out/luajit_ps5_link.elf)"
}

case ${1:-} in
fetch) fetch ;;
host) fetch; build_host ;;
test) bash "$native/tests/love/run.sh" "$native/build/host/akeno" ;;
ps5-luajit) fetch; build_ps5_luajit ;;
*) echo "usage: $0 fetch|host|test|ps5-luajit" >&2; exit 2 ;;
esac
