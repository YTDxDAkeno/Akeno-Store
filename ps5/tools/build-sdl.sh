#!/usr/bin/env bash
# Akeno Gaming Hub - builds SDL 2 for the PS5 title from ps5-payload-dev's fork (zlib license)
# at the commit OpenRCT2 for PS5 runs on hardware, with that port's patches (patches/sdl).
# Video is SDL's VideoOut framebuffer driver drawn by the software renderer; audio, ScePad and
# the IME dialog come from the same fork.
set -euo pipefail

#
#   build-sdl.sh                         the hub's SDL (.deps/ps5)
#   build-sdl.sh gl <ps5-opengl> <sdk>   the same SDL plus ps5-opengl's EGL video driver as a second
#                                        driver "ps5gl" (.deps/ps5-gl; ps5/sdl-gl, AKENO_GL=1 builds)
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
deps="$root/.deps"
prefix="$deps/ps5"
build="$root/build/sdl"
commit=ee4c47dc0d617b3bc8f35108f9956baf228a1322
hash=869cf9d26ae7ff9f73c05762f0a5cc988655d90bd7ce9167c4d4e0d76634dd31
archive="$deps/downloads/SDL-$commit.tar.gz"
mkdir -p "$deps/downloads" "$deps/src"
variant=
gl_flags=
if [[ ${1:-} == gl ]]; then
    gl_src=$2 gl_sdk=$3
    variant=-gl
    prefix="$deps/ps5-gl"
    build="$root/build/sdl-gl"
    gl_flags="-ffunction-sections -fdata-sections -DAKENO_SDL_PS5GL=1 -isystem $gl_sdk/include"
fi
stamp="$prefix/.sdl$variant-$commit"
[[ -z $variant ]] || stamp+="-$(cat "$root/sdl-gl/SDL_akeno_ps5gl.c" "$gl_src/integration/SDL2/SDL_ps5g19.c" | sha256sum | cut -c1-12)"

if [[ -f $prefix/lib/libSDL2.a && -f $stamp ]]; then
    echo "SDL2$variant: $prefix/lib/libSDL2.a (cached)"
    exit 0
fi
source="$deps/src/SDL-$commit$variant"
[[ -z $variant ]] || gl_flags+=" -I$source/src" # SDL_ps5g19.c includes "SDL_internal.h", "video/..."
rm -rf "$source"
if [[ -f $archive ]] && echo "$hash  $archive" | sha256sum --check --quiet 2>/dev/null ||
    { curl -fsSL -o "$archive.part" "https://github.com/ps5-payload-dev/SDL/archive/$commit.tar.gz" 2>/dev/null &&
        echo "$hash  $archive.part" | sha256sum --check --quiet && mv "$archive.part" "$archive"; }; then
    tar -xf "$archive" -C "$deps/src" --exclude='*/android-project-ant'
else
    # Archive downloads may be blocked; git verifies the same tree through the commit hash.
    rm -f "$archive.part"
    git clone -q --filter=blob:none --no-checkout https://github.com/ps5-payload-dev/SDL.git "$source"
    git -C "$source" -c advice.detachedHead=false checkout -q "$commit"
    [[ $(git -C "$source" rev-parse HEAD) == "$commit" ]]
    rm -rf "$source/.git" "$source/android-project-ant"
fi
for patch in "$root"/patches/sdl/*.patch; do
    patch -d "$source" -p1 --quiet <"$patch"
done
if [[ -n $variant ]]; then
    # ps5-opengl's driver next to SDL's "ps5" driver (VideoOut stays first and the default).
    cp "$gl_src/integration/SDL2/ps5g19_display.h" "$root/sdl-gl/SDL_akeno_ps5gl.c" "$source/src/video/ps5/"
    cp "$gl_src/integration/SDL2/SDL_ps5g19.c" "$source/src/video/ps5/SDL_ps5g19.c.inc"
    sed -i 's/#include "SDL_ps5g19.c"/#include "SDL_ps5g19.c.inc"/' "$source/src/video/ps5/SDL_akeno_ps5gl.c"
    sed -i 's/^extern VideoBootStrap PS5_bootstrap;$/&\n#ifdef AKENO_SDL_PS5GL\nextern VideoBootStrap PS5GL_bootstrap;\n#endif/' \
        "$source/src/video/SDL_sysvideo.h"
    sed -i 's/^    &PS5_bootstrap,$/&\n#ifdef AKENO_SDL_PS5GL\n    \&PS5GL_bootstrap,\n#endif/' "$source/src/video/SDL_video.c"
    grep -q PS5GL_bootstrap "$source/src/video/SDL_video.c"
    grep -q PS5GL_bootstrap "$source/src/video/SDL_sysvideo.h"
fi
rm -rf "$build"
cmake -S "$source" -B "$build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$root/cmake/ps5.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST=OFF -DSDL_OPENGL=OFF -DSDL_LIBSAMPLERATE=OFF \
    -DSDL_LOADSO=OFF ${gl_flags:+-DCMAKE_C_FLAGS="$gl_flags"} >"$build.log" 2>&1 || { tail -40 "$build.log"; exit 1; }
ninja -C "$build" install >>"$build.log" 2>&1 || { tail -40 "$build.log"; exit 1; }
touch "$stamp"
echo "SDL2$variant: $prefix/lib/libSDL2.a"
