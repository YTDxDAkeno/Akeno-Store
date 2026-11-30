#!/usr/bin/env bash
# Akeno Gaming Hub - builds the PS5 title folder PPSA90410 and its install ZIP.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   bash ps5/build.sh            fetch the pinned tools, build, sign, package
#
# Output: ps5/dist/PPSA90410/ (eboot.bin, sce_module/libc.prx, sce_sys/, assets/) and
# ps5/dist/PPSA90410.zip with the title folder at the top, the layout ShadowMountPlus,
# ProsperoStore and Akeno itself install. Requires Linux or WSL with clang-18, lld-18,
# llvm-18, cmake, ninja, python3 (Pillow for the icon), git, curl, wget, unzip.
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd -- "$root/.." && pwd)
src="$repo/native"
deps="$root/.deps"
prefix="$deps/ps5"
native="$deps/native-app"
sdk="$native/.deps/native/ps5-payload-sdk"
tool="$native/build/host/ps5-native-tool"
build="$root/build"
dist="$root/dist"
title_id=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$root/sce_sys/param.json")
version=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["contentVersion"])' "$root/sce_sys/param.json")
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

echo "==> [1/6] Toolchain (public PS5 payload SDK, ps5-native-tool, libc.prx)"
bash "$root/tools/fetch-toolchain.sh" | sed 's/^/    /'
bash "$root/tools/build-runtime.sh" | sed 's/^/    /'
echo "==> [2/6] SDL 2 for the title, integrated runtimes"
bash "$root/tools/build-sdl.sh" | sed 's/^/    /'
# RPG Maker 2000/2003: EasyRPG Player 0.8.1.1 built from pinned sources into Akeno's eboot.
zlib_dir="$root/.deps/native-app/.deps/native/zlib/zlib-1.3.2"
bash "$src/tools/easyrpg.sh" ps5 "$root/tools/ps5-cc" "$root/tools/ps5-c++" "$prefix/include/SDL2" "$zlib_dir" |
    sed 's/^/    /'
runtime_libs=("$src/build/easyrpg/ps5/libakeno-easyrpg.a")
# Windows: the title side of Wine's PS5 drivers from Prospero Win v0.3.0 (LGPL-2.1-or-later);
# Wine itself is the "wine" component the title downloads. AKENO_WINE=0 builds without it.
wine=${AKENO_WINE:-1}
wine_flags=()
wine_stubs=
if [[ $wine == 1 ]]; then
    bash "$src/tools/wine.sh" ps5 "$root/tools/ps5-cc" "$sdk/bin/prospero-lld" | sed 's/^/    /'
    runtime_libs+=("$src/build/wine/ps5/libakeno-wine.a")
    wine_flags=(-DAKENO_WITH_WINE=1)
    wine_stubs="$src/build/wine/ps5/stubs/libSceAgc.so $src/build/wine/ps5/stubs/libSceAgcDriver.so"
fi
# ---- GL foundation (native/tools/opengl.sh): AKENO_GL=1 links ps5-opengl (OpenGL 4.6/EGL, GPL-3.0+,
# Mesa MIT) and the Diagnose "OpenGL-Test". Off by default until it is checked on a console.
gl=${AKENO_GL:-0}
gl_flags=()
if [[ $gl == 1 ]]; then
    bash "$src/tools/opengl.sh" ps5 | tail -1 | sed 's/^/    /'
    gl_sdk="$src/build/opengl/ps5/sdk"
    # libPS5OpenGL.a is a GROUP script of bare archive names; ps5-link groups all archives anyway.
    for archive in $(sed -n 's/^  \(lib[A-Za-z0-9_.]*\.a\)$/\1/p' "$gl_sdk/lib/libPS5OpenGL.a"); do
        runtime_libs+=("$gl_sdk/lib/$archive")
    done
    runtime_libs+=("$src/build/opengl/ps5/libakeno-gl-shims.a")
    gl_flags=(-DAKENO_WITH_GL=1 -isystem "$gl_sdk/include")
    # Akeno's SDL with ps5-opengl's EGL driver as second video driver "ps5gl" (play mode only).
    bash "$root/tools/build-sdl.sh" gl "$src/build/opengl/src/ps5-opengl" "$gl_sdk" | sed 's/^/    /'
    sdl_lib="$root/.deps/ps5-gl/lib/libSDL2.a"
    # One AGC import stub per module with the functions both GL and Wine import.
    bash "$src/tools/opengl.sh" stubs "$build/agc-stubs" $wine_stubs
    wine_stubs="$build/agc-stubs/libSceAgc.so $build/agc-stubs/libSceAgcDriver.so"
fi
# ---- end GL foundation
# ---- RPG Maker XP/VX/VX Ace (native/tools/mkxpz.sh ps5): AKENO_MKXPZ=1 links mkxp-z 2.4.2 (GPL-2.0+) with Ruby 3.1.3,
# OpenAL Soft, SDL_sound/_image/_ttf, FreeType, PhysFS, Theora as ONE object whose symbols are local except its entry
# point. Draws with OpenGL, so it needs AKENO_GL=1. Off by default until it is checked on a console.
mkxpz=${AKENO_MKXPZ:-0}
mkxpz_flags=()
if [[ $mkxpz == 1 ]]; then
    [[ $gl == 1 ]] || { echo "AKENO_MKXPZ=1 needs AKENO_GL=1 (mkxp-z draws with OpenGL through ps5-opengl)" >&2; exit 1; }
    bash "$src/tools/mkxpz.sh" ps5 | tail -1 | sed 's/^/    /'
    runtime_libs+=("$src/build/mkxpz-ps5/libakeno-mkxpz.a")
    mkxpz_flags=(-DAKENO_WITH_MKXPZ=1)
fi
# ---- end RPG Maker XP/VX/VX Ace
# ---- Linux runtime (native/tools/linux-runtime.sh): AKENO_LINUX=1 links the ELF loader and Linux ABI (after PokeMMO
# Prospero, GPL-3.0-or-later, and PokeMMO-NX, MIT) with the virtual SDL2 into the title. Off by default until it is
# checked on a console; the hub never initialises it (play mode only).
linux=${AKENO_LINUX:-0}
linux_flags=()
if [[ $linux == 1 ]]; then
    bash "$src/tools/linux-runtime.sh" ps5 "$root/tools/ps5-cc" "$zlib_dir" "$prefix" | sed 's/^/    /'
    runtime_libs+=("$src/build/linux/ps5/libakeno-linux.a")
    linux_flags=(-DAKENO_WITH_LINUX=1 -DAKENO_LINUX_SDL2=1 -DAKENO_LINUX_CXX_DIR='"/app0/assets/linux/lib"'
        -I"$src/src/play/linux" -I"$src/src/play/linux/loader/include")
fi
# ---- end Linux runtime

# ---- HTML5 runtime (native/src/play/html5 + QuickJS-ng v0.10.1, MIT; native/tools/quickjs.sh):
# AKENO_HTML5=1 builds it in. Off by default until it is checked on a console.
html5=${AKENO_HTML5:-0}
html5_flags=()
html5_sources=()
if [[ $html5 == 1 ]]; then
    bash "$src/tools/quickjs.sh" ps5 "$root/tools/ps5-cc" | sed 's/^/    /'
    runtime_libs+=("$src/build/quickjs/ps5/libakeno-quickjs.a")
    html5_flags=(-DAKENO_WITH_HTML5=1 -I"$src/build/quickjs/src")
    html5_sources=($(cd "$src" && ls src/play/html5/*.cpp))
fi
# ---- end HTML5 runtime

# ---- Java (native/tools/java.sh): AKENO_JAVA=1 links HotSpot and the core JDK natives of the
# OpenJDK 25 PS5 port (GPL-2.0 with Classpath Exception) into the eboot. Off by default: linked,
# but never started on a console. The class library is the "jvm" component.
java=${AKENO_JAVA:-0}
java_flags=()
java_link=0
if [[ $java == 1 ]]; then
    [[ -f $src/build/java/ps5/lib/libakeno-jvm.a ]] || bash "$src/tools/java.sh" all | sed 's/^/    /'
    runtime_libs+=("$src/build/java/ps5/lib/libakeno-jvm.a" "$src/build/java/ps5/lib/libakeno-jdk.a"
        "$src/build/java/ps5/lib/libakeno-jvm-libc.a")
    java_flags=(-DAKENO_WITH_JAVA=1 -DAKENO_JAVA_EMBEDDED=1 -I"$src/build/java/ps5/include")
    java_link=1
fi
# ---- end Java

# ---- Ren'Py 7 (native/tools/renpy7.sh, docs/runtimes/renpy.md): AKENO_RENPY=1 links Ren'Py 7.8.7 (MIT) on
# CPython 2.7.18 (PSF) with pygame_sdl2 (zlib/LGPL), FFmpeg 4.3.1 (LGPL) and its libraries, for Ren'Py 6.99/7 games,
# and packs the engine as assets/renpy7. Needs the GL build (Ren'Py draws only with OpenGL). Off by default until it
# is checked on a console; play mode only.
renpy=${AKENO_RENPY:-0}
renpy_flags=()
if [[ $renpy == 1 ]]; then
    [[ $gl == 1 ]] || { echo "AKENO_RENPY=1 needs AKENO_GL=1 (Ren'Py draws only with OpenGL)" >&2; exit 1; }
    bash "$src/tools/renpy7.sh" ps5 | tail -2 | sed 's/^/    /'
    runtime_libs+=("$src/build/renpy7/ps5/libakeno-renpy7.a")
    renpy_flags=(-DAKENO_WITH_RENPY7=1)
fi
# ---- end Ren'Py 7

echo "==> [3/6] Compiling Akeno for the PS5"
# Objects depend on the runtime selection: start over when it changed.
stamp="wine=$wine gl=$gl linux=$linux html5=$html5 java=$java mkxpz=$mkxpz renpy=$renpy"
if [[ ! -f $build/obj/.runtimes || $(cat "$build/obj/.runtimes") != "$stamp" ]]; then
    rm -rf "$build/obj"
fi
mkdir -p "$build/obj"
echo "$stamp" >"$build/obj/.runtimes"
includes=(-I"$src/src" -I"$src/third_party/yyjson" -I"$src/third_party/monocypher" -I"$src/third_party/miniz"
    -I"$src/third_party/picosha2" -I"$src/third_party/stb" -I"$src/third_party/qrcodegen" -I"$prefix/include/SDL2")
cxx_sources=($(cd "$src" && ls src/core/*.cpp src/net/*.cpp src/stores/*.cpp src/install/*.cpp src/runtime/*.cpp \
    src/play/*.cpp src/play/host/*.cpp src/ui/*.cpp src/main.cpp src/platform/ps5.cpp src/platform/ps5_http.cpp src/platform/ps5_unlock.cpp src/platform/elevation/elevation.cpp)
    ${html5_sources[@]+"${html5_sources[@]}"})
c_sources=(third_party/yyjson/yyjson.c third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c
    third_party/miniz/miniz.c third_party/miniz/miniz_tdef.c third_party/miniz/miniz_tinfl.c third_party/miniz/miniz_zip.c
    third_party/qrcodegen/qrcodegen.c)
objects=()
compile() {
    local source=$1 object=$2
    if [[ $source == *.cpp ]]; then
        "$root/tools/ps5-c++" -std=c++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
            -Wall -Wno-missing-field-initializers -DAKENO_ASSET_DIR='"/app0/assets"' -DAKENO_WITH_EASYRPG=1 \
            ${wine_flags[@]+"${wine_flags[@]}"} ${gl_flags[@]+"${gl_flags[@]}"} ${linux_flags[@]+"${linux_flags[@]}"} ${html5_flags[@]+"${html5_flags[@]}"} ${java_flags[@]+"${java_flags[@]}"} ${mkxpz_flags[@]+"${mkxpz_flags[@]}"} ${renpy_flags[@]+"${renpy_flags[@]}"} "${includes[@]}" \
            -c "$src/$source" -o "$object"
    else
        "$root/tools/ps5-cc" -std=gnu11 -O2 -ffunction-sections -fdata-sections -DMINIZ_NO_TIME \
            "${includes[@]}" -c "$src/$source" -o "$object"
    fi
}
pids=()
for source in "${cxx_sources[@]}" "${c_sources[@]}"; do
    object="$build/obj/${source//\//_}.o"
    objects+=("$object")
    if [[ ! -f $object || $src/$source -nt $object || -n $(find "$src/src" -name '*.hpp' -newer "$object" -print -quit) ]]; then
        compile "$source" "$object" &
        pids+=($!)
        if (( ${#pids[@]} >= jobs )); then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
    fi
done
for pid in "${pids[@]}"; do wait "$pid"; done

echo "==> [4/6] Linking and signing eboot.bin"
# With Wine the image goes above 4 GiB, as Prospero Win's title does (32-bit programs load low).
PS5_LINK_HIGH=$wine PS5_LINK_JVM=$java_link PS5_LINK_STUBS="$wine_stubs" \
    "$root/tools/ps5-link" "${objects[@]}" "${runtime_libs[@]}" "${sdl_lib:-$prefix/lib/libSDL2.a}" -o "$build/eboot.elf"
mkdir -p "$build/tile"
"$root/tools/ps5-cc" -std=gnu11 -O2 -c "$root/tile/main.c" -o "$build/tile/main.o"
"$root/tools/ps5-link" "$build/tile/main.o" -o "$build/tile/eboot.elf"
# Refuse modules the console could not map (this caught CE-107750-0 on the first build).
python3 "$root/tools/check-module.py" "$build/eboot.elf" "$build/tile/eboot.elf"
echo "==> [5/6] Launch payload"
PS5_PAYLOAD_SDK="$sdk" "$sdk/bin/prospero-clang" -O2 -Wall -o "$build/akeno-launch.elf" "$root/payload/launch.c" \
    -lSceSystemService -lSceUserService
grep -q "AKENO-LAUNCH-REQUESTER-SLOT-0001" "$build/akeno-launch.elf"
# --- tiles: takes removed titles off the home screen (sceAppInstUtilAppUnInstall, as ProsperoStore's worker)
PS5_PAYLOAD_SDK="$sdk" "$sdk/bin/prospero-clang" -O2 -Wall -o "$build/akeno-unregister.elf" "$root/payload/unregister.c" \
    -lSceAppInstUtil -lSceUserService
# --- elevation: the one-shot upstream Lapy helper (MIT), so the restricted play-mode process can elevate itself to
# list /data without etaHEN's command server (native/src/platform/elevation, ps5_unlock.cpp route 3). drakmor's
# boilerplate ships no helper; it is built from pinned upstream sources with a separate pinned Payload SDK v0.45.
# Best-effort: AKENO_LAPY=0 skips it, and a build failure (no network/SDK) only warns — play mode then reports
# "no helper ELF" and the etaHEN / request-file routes still run.
lapy=${AKENO_LAPY:-1}
lapy_elf=
if [[ $lapy == 1 ]]; then
    if python3 "$root/tools/build-lapy-helper.py" "$title_id" "$build/lapy" >"$build/lapy.log" 2>&1; then
        lapy_elf="$build/lapy/lapy.elf"
        echo "    Lapy helper: $(sed -n 's/^Lapy helper verified: //p' "$build/lapy.log")"
    else
        echo "    WARN: Lapy helper not built (see $build/lapy.log); play mode falls back to etaHEN/request-file routes"
    fi
fi

echo "==> [6/6] Title folder $title_id ($version)"
app="$dist/$title_id"
rm -rf "$app"
mkdir -p "$app/sce_sys" "$app/sce_module" "$app/assets/fonts" "$app/assets/payload" "$app/assets/tile" "$app/assets/catalog" "$app/licenses"
"$tool" self --sign --in "$build/eboot.elf" --out "$app/eboot.bin" --magic 0x1D3D154F >/dev/null
cp "$native/runtime/libc.prx" "$app/sce_module/libc.prx"
cp "$root/sce_sys/param.json" "$app/sce_sys/param.json"
[[ -f $root/sce_sys/icon0.png ]] || python3 "$root/tools/make-icon.py" "$root/sce_sys/icon0.png"
cp "$root/sce_sys/icon0.png" "$app/sce_sys/icon0.png"
cp "$src/assets/fonts/"*.ttf "$app/assets/fonts/"
cp "$src/assets/catalog/akeno.json" "$app/assets/catalog/akeno.json"
cp "$build/akeno-launch.elf" "$app/assets/payload/akeno-launch.elf"
cp "$build/akeno-unregister.elf" "$app/assets/payload/akeno-unregister.elf" # --- tiles
# --- elevation: ship the Lapy helper and its MIT licence when it was built (see above)
if [[ -n $lapy_elf && -f $lapy_elf ]]; then
    cp "$lapy_elf" "$app/assets/payload/lapy.elf"
    cp "$build/lapy/lapy-manifest.json" "$app/assets/payload/lapy-manifest.json"
    cp "$build/lapy/Lapy-MIT.txt" "$app/licenses/Lapy-MIT.txt"
fi
"$tool" self --sign --in "$build/tile/eboot.elf" --out "$app/assets/tile/eboot.bin" --magic 0x1D3D154F >/dev/null
cp "$native/runtime/libc.prx" "$app/assets/tile/libc.prx"
cp "$repo/LICENSE" "$app/licenses/Akeno-GPL-3.0.txt"
cp "$src/assets/fonts/Inter-LICENSE.txt" "$app/licenses/Inter-OFL.txt"
cp "$repo/THIRD_PARTY_LICENSES.md" "$app/licenses/THIRD_PARTY_LICENSES.md"
# The integrated runtimes' licences travel with the binary that contains them.
easyrpg_src="$src/build/easyrpg/src"
cp "$easyrpg_src/player/COPYING" "$app/licenses/EasyRPG-Player-GPL-3.0.txt"
cp "$easyrpg_src/liblcf/COPYING" "$app/licenses/liblcf-MIT.txt"
cp "$easyrpg_src/pixman/COPYING" "$app/licenses/pixman-MIT.txt"
cp "$easyrpg_src/libpng/LICENSE" "$app/licenses/libpng.txt"
cp "$easyrpg_src/fmt/LICENSE" "$app/licenses/fmt-MIT.txt"
cp "$easyrpg_src/inih/LICENSE.txt" "$app/licenses/inih-BSD-3-Clause.txt"
# ---- EasyRPG music codecs and code-page tables
cp "$easyrpg_src/ogg/COPYING" "$app/licenses/libogg-BSD-3-Clause.txt"
cp "$easyrpg_src/vorbis/COPYING" "$app/licenses/libvorbis-BSD-3-Clause.txt"
cp "$easyrpg_src/mpg123/COPYING" "$app/licenses/mpg123-LGPL-2.1.txt"
cp "$easyrpg_src/speexdsp/COPYING" "$app/licenses/speexdsp-BSD-3-Clause.txt"
cp "$easyrpg_src/encoding/LICENSE" "$app/licenses/whatwg-encoding-BSD-3-Clause-CC-BY-4.0.txt"
# ---- end EasyRPG codecs
cp "$zlib_dir/LICENSE" "$app/licenses/zlib.txt"
if [[ $gl == 1 ]]; then
    # GL foundation: ps5-opengl (GPL-3.0-or-later) with its Mesa, OpenGNM and PSBC licence texts.
    gl_src="$src/build/opengl/src/ps5-opengl"
    cp "$gl_src/LICENSE" "$app/licenses/ps5-opengl-GPL-3.0.txt"
    cp "$gl_src/THIRD_PARTY_NOTICES.md" "$app/licenses/ps5-opengl-THIRD_PARTY_NOTICES.md"
    mkdir -p "$app/licenses/ps5-opengl"
    cp -r "$gl_src/LICENSES/." "$app/licenses/ps5-opengl/"
    cp "$gl_src/third_party/opengnm-psbc/LICENSE" "$app/licenses/ps5-opengl/OpenGNM-PSBC-LICENSE.txt"
fi
# ---- RPG Maker XP/VX/VX Ace: licences of everything in the mkxp-z object, tsukuru-player's RGSS compatibility script
if [[ $mkxpz == 1 ]]; then
    mk_src="$src/build/mkxpz-ps5/src"
    mkdir -p "$app/licenses/mkxp-z" "$app/assets/mkxpz"
    cp "$mk_src/mkxp-z/COPYING" "$app/licenses/mkxp-z/mkxp-z-GPL-2.0.txt"
    cp "$mk_src/ruby/COPYING" "$app/licenses/mkxp-z/Ruby-COPYING.txt"
    cp "$mk_src/ruby/BSDL" "$app/licenses/mkxp-z/Ruby-BSDL.txt"
    cp "$mk_src/openal-soft/COPYING" "$app/licenses/mkxp-z/OpenAL-Soft-LGPL-2.0.txt"
    cp "$mk_src/physfs/LICENSE.txt" "$app/licenses/mkxp-z/PhysFS-zlib.txt"
    cp "$mk_src/sdl_image/LICENSE.txt" "$app/licenses/mkxp-z/SDL_image-zlib.txt"
    cp "$mk_src/sdl_ttf/LICENSE.txt" "$app/licenses/mkxp-z/SDL_ttf-zlib.txt"
    cp "$mk_src/sdl_sound/LICENSE.txt" "$app/licenses/mkxp-z/SDL_sound-zlib.txt"
    cp "$mk_src/freetype/docs/FTL.TXT" "$app/licenses/mkxp-z/FreeType-FTL.txt"
    cp "$mk_src/theora/COPYING" "$app/licenses/mkxp-z/Theora-BSD-3-Clause.txt"
    cp "$src/assets/mkxpz/rgss_compat.rb" "$app/assets/mkxpz/rgss_compat.rb"
    cp -r "$src/build/mkxpz-ps5/rubylib" "$app/assets/mkxpz/ruby" # Ruby's .rb standard library parts
fi
# ---- end RPG Maker XP/VX/VX Ace
if [[ $renpy == 1 ]]; then
    # --- Ren'Py 7: the engine folder (Ren'Py's and pygame_sdl2's Python, the standard library zip, the packages
    # with their licences) and the licences of what libakeno-renpy7.a contains
    cp -r "$src/build/renpy7/host/engine/renpy7" "$app/assets/renpy7"
    # Ship the current boot script even when the engine came from a cache: stages.sh copies it into the engine,
    # but a cached engine may predate a change to it (native/src/play/renpy/renpy7_boot.py).
    cp "$src/src/play/renpy/renpy7_boot.py" "$app/assets/renpy7/akeno_boot.py"
    bash "$src/tools/renpy7.sh" licenses "$app/licenses"
fi
if [[ $linux == 1 ]]; then
    # Linux runtime: the loader's MIT notice; the C++ runtime the guest sees as /lib (GCC Runtime Library Exception).
    cp "$src/src/play/linux/loader/LICENSES/PokeMMO-NX-MIT.txt" "$app/licenses/PokeMMO-NX-MIT.txt"
    mkdir -p "$app/assets/linux/lib"
    cp "$src/build/linux/ps5/lib/." -r "$app/assets/linux/lib/" 2>/dev/null || true
fi
if [[ $html5 == 1 ]]; then
    cp "$src/build/quickjs/src/LICENSE" "$app/licenses/QuickJS-ng-MIT.txt"
fi
if [[ $wine == 1 ]]; then
    # Prospero Win's title side (and src/play/windows/akeno_wine.c, adapted from it): LGPL-2.1-or-later.
    cp "$src/build/wine/src/prospero-win/LICENSE" "$app/licenses/Prospero-Win-LGPL-2.1.txt"
    cp "$src/build/wine/src/prospero-win/LICENSING.md" "$app/licenses/Prospero-Win-LICENSING.md"
    # --- Windows runtime: Wine's setup script (LGPL-2.1-or-later, Wine 490f6d5) for the prefixes Akeno makes
    mkdir -p "$app/assets/wine"
    cp "$src/assets/wine/wine.inf" "$app/assets/wine/wine.inf"
fi
# --- Java --- GPL-2.0 with Classpath Exception: licence texts plus the source pins (written offer:
# the patched source is the pinned FreeBSD OpenJDK + the port's and Akeno's patches, java.sh).
if [[ $java == 1 ]]; then
    mkdir -p "$app/licenses/openjdk"
    cp "$src/build/java/ps5/"{LICENSE,ASSEMBLY_EXCEPTION,ADDITIONAL_LICENSE_INFO,EMBEDDED-RUNTIME-NOTICES.md,SOURCES} \
        "$app/licenses/openjdk/"
fi
# --- end Java ---
chmod -R 0777 "$app"
"$tool" self --inspect --file "$app/eboot.bin" | sed 's/^/    /'
"$tool" self --inspect --file "$app/sce_module/libc.prx" | grep -E "integrity" | sed 's/^/    libc.prx /'

# The ZIP holds the title folder at the top, with fixed timestamps for reproducible bytes.
python3 - "$dist" "$title_id" <<'PY'
import hashlib, os, sys, zipfile
dist, title = sys.argv[1], sys.argv[2]
root = os.path.join(dist, title)
out = os.path.join(dist, title + ".zip")
with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
    for folder, dirs, files in os.walk(root):
        dirs.sort()
        # Directory entries carry 0777 too: the console starts only titles every user can read.
        entry = zipfile.ZipInfo(os.path.relpath(folder, dist) + "/", date_time=(2026, 11, 27, 0, 0, 0))
        entry.external_attr = (0o40777 << 16) | 0x10
        archive.writestr(entry, b"")
        for name in sorted(files):
            path = os.path.join(folder, name)
            info = zipfile.ZipInfo(os.path.relpath(path, dist), date_time=(2026, 11, 27, 0, 0, 0))
            info.external_attr = (0o100777 << 16)
            info.compress_type = zipfile.ZIP_DEFLATED
            with open(path, "rb") as source:
                archive.writestr(info, source.read())
os.replace(out + ".part", out)
digest = hashlib.sha256(open(out, "rb").read()).hexdigest()
with open(os.path.join(dist, "SHA256SUMS"), "w") as sums:
    sums.write(f"{digest}  {title}.zip\n")
    for folder, _, files in os.walk(root):
        for name in sorted(files):
            path = os.path.join(folder, name)
            sums.write(f"{hashlib.sha256(open(path,'rb').read()).hexdigest()}  {os.path.relpath(path, dist)}\n")
print(f"    {out}: {os.path.getsize(out)} bytes, sha256 {digest}")
PY
echo "Done: $app"
