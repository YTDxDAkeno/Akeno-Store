#!/usr/bin/env bash
# Akeno Gaming Hub - RPG Maker XP / VX / VX Ace runtime: mkxp-z (GPL-2.0-or-later) with
# Ruby 3.1.3 (mkxp-z's MRI branch, BSD-2-Clause/Ruby licence) and SDL_sound (zlib).
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/mkxpz.sh fetch   pinned sources into native/build/mkxpz/src
#   native/tools/mkxpz.sh host    Ruby, SDL_sound and mkxp-z for the Linux host
#                                 (native/build/mkxpz/host/bin/mkxp-z; system SDL2, SDL2_image,
#                                 SDL2_ttf, OpenAL, PhysFS, Vorbis, Theora, pixman, uchardet)
#   native/tools/mkxpz.sh test    runs the self-made test game (no RTP, no game data) under Xvfb
#
# mkxp-z needs OpenGL (GL 3.x or GLES 2): on the PS5 it waits for the GL foundation
# (native/tools/opengl.sh) and a cross-built Ruby; see docs/runtimes/mkxp-z.md. The RTP is
# never bundled: games that need it read the player's own copy (mkxp.json "RTP").
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
root="$native/build/mkxpz"
src="$root/src"
jobs=${BUILD_JOBS:-2}

# name url ref commit
pins=(
    "mkxp-z https://github.com/mkxp-z/mkxp-z v2.4.2 290ffe1135142d91a40b8f295a7b8e284f432c9a"
    "ruby https://github.com/mkxp-z/ruby mkxp-z-3.1.3 4d85560cf65938d7883a323bf553acad1faf5eae"
    "sdl_sound https://github.com/mkxp-z/SDL_sound git cfb2533eb3bac3700015cbd87cc623bea1467239"
)

fetch() {
    mkdir -p "$src"
    local pin name url ref commit
    for pin in "${pins[@]}"; do
        read -r name url ref commit <<<"$pin"
        [[ -f $src/$name/.akeno-$commit ]] && continue
        rm -rf "$src/$name"
        git -c advice.detachedHead=false clone -q --depth 1 --branch "$ref" "$url" "$src/$name"
        [[ $(git -C "$src/$name" rev-parse HEAD) == "$commit" ]] ||
            { echo "$name: $ref is no longer $commit" >&2; exit 1; }
        touch "$src/$name/.akeno-$commit"
        echo "  $name $ref ($commit)"
    done
}

build_host() {
    local prefix="$root/host"
    mkdir -p "$prefix"
    for module in sdl2 SDL2_image SDL2_ttf openal physfs vorbisfile theora pixman-1 uchardet freetype2 libpng libjpeg zlib; do
        pkg-config --exists "$module" || { echo "missing host package for $module (see docs/runtimes/mkxp-z.md)" >&2; exit 1; }
    done
    if [[ ! -f $prefix/lib/libruby.so.3.1 ]]; then
        # mkxp-z's own Linux recipe (linux/Makefile): shared libruby, extensions linked in.
        (cd "$src/ruby" && { [[ -x configure ]] || autoreconf -i >/dev/null; } &&
            ./configure -q --prefix="$prefix" --enable-shared --disable-install-doc --disable-rubygems \
                --with-static-linked-ext --with-out-ext=openssl,readline,dbm,gdbm --without-gmp >"$root/ruby-configure.log" &&
            make -j"$jobs" >"$root/ruby-build.log" 2>&1 && make install >>"$root/ruby-build.log" 2>&1) ||
            { tail -30 "$root/ruby-build.log" "$root/ruby-configure.log" 2>/dev/null; exit 1; }
    fi
    if [[ ! -f $prefix/lib/libSDL2_sound.a ]]; then
        cmake -S "$src/sdl_sound" -B "$root/build-sdl_sound" -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib -DSDLSOUND_BUILD_SHARED=OFF \
            -DSDLSOUND_BUILD_STATIC=ON -DSDLSOUND_BUILD_TEST=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON >"$root/sdl_sound.log"
        ninja -C "$root/build-sdl_sound" -j"$jobs" install >>"$root/sdl_sound.log"
    fi
    # mkxp-z 2.4.2 links GNU libiconv/libcharset on Linux; glibc has iconv_open built in and
    # libcharset is not used, so empty archives satisfy the lookup.
    local lib
    for lib in iconv charset; do [[ -f $prefix/lib/lib$lib.a ]] || ar rc "$prefix/lib/lib$lib.a"; done
    # The pinned meson (shared with tools/opengl.sh).
    local venv="$native/build/opengl/venv"
    [[ -x $venv/bin/meson ]] || { python3 -m venv "$venv" && "$venv/bin/pip" install -q meson==1.10.1; }
    export PATH="$venv/bin:$PATH"
    export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
    # Inside the source tree: the embedded assets are named after their path relative to it.
    local build="$src/mkxp-z/build-akeno"
    [[ -f $build/build.ninja ]] || meson setup "$build" "$src/mkxp-z" --buildtype=release -Dmri_version=3.1 -Dshared_fluid=false -Dstatic_executable=false \
        -Dcpp_args="-I$prefix/include -I$prefix/include/SDL2" -Dcpp_link_args="-L$prefix/lib -Wl,-rpath,$prefix/lib -Wl,--no-as-needed -ltheoradec" >"$root/mkxpz-configure.log" ||
        { tail -30 "$root/mkxpz-configure.log"; exit 1; }
    ninja -C "$build" -j"$jobs" >"$root/mkxpz-build.log" || { grep -m5 -B2 -A8 "error" "$root/mkxpz-build.log"; exit 1; }
    mkdir -p "$prefix/bin"
    cp "$build/mkxp-z.x86_64" "$prefix/bin/mkxp-z"
    echo "mkxp-z: $prefix/bin/mkxp-z"
}

# ---- PS5 stage 1: Ruby 3.1.3 as a static library for x86_64-sie-ps5 (libruby-static.a).
# The PS5 libc is FreeBSD's, so configure runs as --host=x86_64-pc-freebsd13 with Akeno's
# ps5-cc. No fork/daemon/dlopen on the console; extensions statically linked, the ones needing
# sockets, terminals or dlopen left out. Answers configure cannot test when cross-compiling, or
# where the payload SDK's headers differ from what links, are given as cache variables.
build_ps5_ruby() {
    # Not under $root: that may be a shared, read-only cache (symlink).
    local out="$native/build/mkxpz-ps5" repo cc
    repo=$(cd "$native/.." && pwd)
    cc="$repo/ps5/tools/ps5-cc"
    [[ -x $cc ]] || { echo "ps5/tools/ps5-cc missing" >&2; exit 1; }
    mkdir -p "$out"
    # Cross builds want a baseruby of the same version (3.1.3): the host build (mkxpz.sh host)
    # when it is there, else the system's ruby.
    local baseruby
    baseruby=$(command -v ruby || true)
    if [[ -x $root/host/bin/ruby ]]; then
        # The cache may have been built under another path: library and load path given explicitly.
        local rl="$root/host/lib/ruby/3.1.0"
        printf '#!/bin/sh\nLD_LIBRARY_PATH=%s/host/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH} RUBYLIB=%s:%s/x86_64-linux exec %s/host/bin/ruby "$@"\n' \
            "$root" "$rl" "$rl" "$root" >"$out/baseruby"
        chmod +x "$out/baseruby"
        if "$out/baseruby" -e 'exit RUBY_VERSION == "3.1.3"'; then baseruby="$out/baseruby"; fi
    fi
    [[ -n $baseruby ]] || { echo "a host ruby (baseruby) is needed" >&2; exit 1; }
    # zlib for ext/zlib (Pokémon Essentials uses Zlib): the payload SDK's build from ps5/build.sh.
    local zlib="$repo/ps5/.deps/native-app/.deps/native/zlib/zlib-1.3.2"
    [[ -f $zlib/libz.a ]] || { echo "PS5 zlib missing ($zlib): run bash ps5/build.sh once" >&2; exit 1; }
    mkdir -p "$out/zlib/include" "$out/zlib/lib"
    cp "$zlib/zlib.h" "$zlib/zconf.h" "$out/zlib/include/"
    cp "$zlib/libz.a" "$out/zlib/lib/"
    # Out-of-tree; the shared source may hold a configured host build, so use a clean copy.
    if [[ ! -f $out/src/ruby/.akeno-clean ]]; then
        rm -rf "$out/src/ruby" && mkdir -p "$out/src"
        cp -a "$src/ruby" "$out/src/ruby"
        (cd "$out/src/ruby" && { make distclean >/dev/null 2>&1 || true; })
        touch "$out/src/ruby/.akeno-clean"
    fi
    # Extensions linked into the interpreter (no dlopen on the console): what RGSS scripts and
    # Pokémon Essentials use, the list tsukuru-player's build-ruby.sh (GPL-3.0-or-later) links.
    local exts=zlib,stringio,strscan,date,json,json/parser,json/generator,monitor,digest,digest/md5,digest/sha1,digest/sha2,pathname,cgi/escape,rbconfig/sizeof,fcntl,etc
    # libc gaps (ps5_ruby_shims.c), also in LIBS: mkmf's link checks and the
    # ruby program build-ext links at its end take libruby-static.a, which needs them.
    "$cc" -O2 -Wall -ffunction-sections -fdata-sections -c "$native/src/play/mkxpz/ps5_ruby_shims.c" -o "$out/ps5_ruby_shims.o"
    rm -f "$out/libakeno-ruby-shims.a" && llvm-ar-18 rcs "$out/libakeno-ruby-shims.a" "$out/ps5_ruby_shims.o"
    # mkmf takes a link check as passed only when the output is executable; ps5-link writes the
    # module without the x bit, so the compiler Ruby sees marks it.
    cat >"$out/ps5-cc-x" <<EOF2
#!/bin/sh
"$cc" "\$@" || exit
next=; for arg; do [ -n "\$next" ] && { [ -f "\$arg" ] && chmod +x "\$arg"; next=; }; [ "\$arg" = -o ] && next=1; done; exit 0
EOF2
    chmod +x "$out/ps5-cc-x"
    local b="$out/ruby-build" stamp
    stamp="4 $exts $baseruby"
    [[ $(cat "$b/.akeno-config" 2>/dev/null) == "$stamp" ]] || rm -rf "$b"
    mkdir -p "$b"
    if [[ ! -f $b/Makefile ]]; then
        (cd "$b" && CC="$out/ps5-cc-x" CXX="$repo/ps5/tools/ps5-c++" AR=llvm-ar-18 RANLIB=llvm-ranlib-18 \
            CFLAGS="-O2 -ffunction-sections -fdata-sections" \
            ac_cv_func_fork=no ac_cv_func_vfork=no ac_cv_func_daemon=no ac_cv_func_qsort_s=no \
            ac_cv_func_crypt=yes ac_cv_func_crypt_r=no ac_cv_func_dladdr=no rb_cv_binary_elf=no \
            ac_cv_func_dlopen=no ac_cv_lib_dl_dlopen=no \
            "$out/src/ruby/configure" -q --host=x86_64-pc-freebsd13 --build=x86_64-pc-linux-gnu \
            --prefix="$out/prefix" --disable-shared --enable-static --disable-install-doc --disable-rubygems \
            --disable-jit-support --disable-dln --with-static-linked-ext --without-gmp --with-baseruby="$baseruby" \
            --with-ext="$exts" --with-zlib-dir="$out/zlib" LIBS="$out/libakeno-ruby-shims.a" \
            >"$out/ruby-configure.log" 2>&1) || { tail -30 "$out/ruby-configure.log"; exit 1; }
        echo "$stamp" >"$b/.akeno-config"
    fi
    make -C "$b" -j"$jobs" libruby-static.a >"$out/ruby-make.log" 2>&1 ||
        { grep 'error:' "$out/ruby-make.log" | sort -u | head -20; exit 1; }
    # Extensions and encodings (mkmf runs on the baseruby with the cross configuration).
    make -C "$b" -j"$jobs" exts libencs >>"$out/ruby-make.log" 2>&1 ||
        { grep -E 'error:|Error|rror ' "$out/ruby-make.log" | sort -u | head -20; exit 1; }
    # libruby-static.a carries dummy Init_ext/Init_enc (dmyext.o, dmyenc.o): the full archive swaps
    # them for the real ones and holds every extension and encoding (as tsukuru-player does).
    local full="$out/libruby-full.a" a
    local inc=(-I"$out/src/ruby/include" -I"$b/.ext/include/x86_64-freebsd13" -I"$b" -I"$out/src/ruby")
    [[ -f $b/ext/extinit.c ]] || { echo "ext/extinit.c missing: no static extensions built" >&2; exit 1; }
    "$cc" -O2 "${inc[@]}" -c "$b/ext/extinit.c" -o "$b/ext/extinit.o"
    if [[ -f $b/enc/encinit.c ]]; then "$cc" -O2 "${inc[@]}" -I"$out/src/ruby/enc" -c "$b/enc/encinit.c" -o "$b/enc/encinit.o"; fi
    rm -f "$full"
    {
        echo "CREATE $full"
        echo "ADDLIB $b/libruby-static.a"
        for a in "$b"/enc/libenc.a "$b"/enc/libtrans.a "$b"/ext/*/*.a "$b"/ext/*/*/*.a; do
            if [[ -f $a ]]; then echo "ADDLIB $a"; fi
        done
        echo "SAVE"
        echo "END"
    } | llvm-ar-18 -M
    llvm-ar-18 d "$full" dmyext.o dmyenc.o
    llvm-ar-18 q "$full" "$b/ext/extinit.o"
    if [[ -f $b/enc/encinit.o ]]; then llvm-ar-18 q "$full" "$b/enc/encinit.o"; fi
    llvm-ar-18 s "$full"
    # Link + module check of an embedding test program.
    "$cc" -O2 "${inc[@]}" -c "$native/tests/mkxpz/ruby_ps5_link.c" -o "$out/ruby_ps5_link.o"
    "$repo/ps5/tools/ps5-link" "$out/ruby_ps5_link.o" "$out/libakeno-ruby-shims.a" "$full" "$out/zlib/lib/libz.a" \
        -o "$out/ruby_ps5_link.elf"
    python3 -I "$repo/ps5/tools/check-module.py" "$out/ruby_ps5_link.elf"
    echo "Ruby (PS5): $full ($(llvm-ar-18 t "$full" | wc -l) objects, extensions: $(cd "$b/ext" && find . -name "*.a" | sed "s,^./,,; s,/[^/]*$,," | sort | tr "\n" " "))"
}

# ---- PS5 stage 2: mkxp-z with its libraries as ONE relocatable object for Akeno's eboot.
# Everything mkxp-z needs besides libc, libc++, SDL2 and OpenGL is built from pinned sources;
# ogg, vorbis and pixman come from EasyRPG's pinned sources (tools/easyrpg.sh fetch). The pieces
# are merged with ld.lld -r and every defined symbol except akeno_mkxpz_main is made local
# (llvm-objcopy), so mkxp-z's classes (Bitmap, Graphics, ...), its pixman/vorbis copies and Ruby
# never meet EasyRPG's or Akeno's symbols. libc calls that fail for a play-mode process or end it
# (access, lstat, exit, abort) are redirected to src/play/mkxpz/akeno_mkxpz_ps5.c.
#
# name url tag commit
ps5_pins=(
    "physfs https://github.com/icculus/physfs release-3.2.0 eb3383b532c5f74bfeb42ec306ba2cf80eed988c"
    "openal-soft https://github.com/kcat/openal-soft 1.23.1 d3875f333fb6abe2f39d82caca329414871ae53b"
    "sdl_image https://github.com/libsdl-org/SDL_image release-2.8.2 abcf63aa71b4e3ac32120fa9870a6500ddcdcc89"
    "sdl_ttf https://github.com/libsdl-org/SDL_ttf release-2.22.0 4a318f8dfaa1bb6f10e0c5e54052e25d3c7f3440"
    "freetype https://github.com/freetype/freetype VER-2-13-2 920c5502cc3ddda88f6c7d85ee834ac611bb11cc"
    "theora https://github.com/xiph/theora v1.1.1 7ffd8b2ecfc2d93ae5e16028e7528e609266bfbf"
)

fetch_ps5() {
    local out=$1 pin name url ref commit
    mkdir -p "$out/src"
    for pin in "${ps5_pins[@]}"; do
        read -r name url ref commit <<<"$pin"
        [[ -f $out/src/$name/.akeno-$commit ]] && continue
        rm -rf "$out/src/$name"
        git -c advice.detachedHead=false clone -q --depth 1 --branch "$ref" "$url" "$out/src/$name"
        [[ $(git -C "$out/src/$name" rev-parse HEAD) == "$commit" ]] ||
            { echo "$name: $ref is no longer $commit" >&2; exit 1; }
        touch "$out/src/$name/.akeno-$commit"
        echo "  $name $ref ($commit)"
    done
    # mkxp-z and SDL_sound: a patched copy (the shared source stays as fetched).
    local patch="$native/src/play/mkxpz/mkxp-z-akeno.patch" stamp
    stamp=$(cat "$patch" | sha256sum | cut -c1-16)
    if [[ ! -f $out/src/mkxp-z/.akeno-$stamp ]]; then
        rm -rf "$out/src/mkxp-z" && cp -a "$src/mkxp-z" "$out/src/mkxp-z" && rm -rf "$out/src/mkxp-z/build-akeno"
        patch -d "$out/src/mkxp-z" -p1 -s <"$patch"
        touch "$out/src/mkxp-z/.akeno-$stamp"
        echo "  mkxp-z: $(basename "$patch") applied"
    fi
    [[ -d $out/src/sdl_sound ]] || cp -a "$src/sdl_sound" "$out/src/sdl_sound"
}

# ps5_compile <compiler> <flags...> -- <sources...>: objects into $objdir, listed in $objlist.
ps5_compile() {
    local cc=$1; shift
    local flags=() pids=() source object
    while [[ $1 != -- ]]; do flags+=("$1"); shift; done
    shift
    for source in "$@"; do
        object="$objdir/$(echo "${source#"$out"/src/}" | tr '/' '_').o"
        echo "$object" >>"$objlist"
        if [[ ! -f $object || $source -nt $object ]]; then
            "$cc" "${flags[@]}" -c "$source" -o "$object" 2>>"$out/mkxpz-ps5-warnings.log" &
            pids+=($!)
            if ((${#pids[@]} >= jobs)); then wait "${pids[0]}" || { echo "failed: $source" >&2; exit 1; }; pids=("${pids[@]:1}"); fi
        fi
    done
    for pid in "${pids[@]}"; do wait "$pid" || { echo "a compile failed (see $out/mkxpz-ps5-warnings.log)" >&2; exit 1; }; done
}

build_ps5() {
    local out="$native/build/mkxpz-ps5" repo
    repo=$(cd "$native/.." && pwd)
    local cc="$repo/ps5/tools/ps5-cc" cxx="$repo/ps5/tools/ps5-c++"
    local sdl_inc="$repo/ps5/.deps/ps5/include/SDL2" ers="$native/build/easyrpg/src"
    [[ -f $out/libruby-full.a ]] || build_ps5_ruby
    [[ -f $sdl_inc/SDL.h ]] || { echo "PS5 SDL headers missing: run bash ps5/build.sh once" >&2; exit 1; }
    [[ -f $ers/ogg/src/framing.c && -f $ers/pixman/pixman/pixman.c ]] || bash "$native/tools/easyrpg.sh" fetch
    fetch_ps5 "$out"
    local s="$out/src" p="$out/prefix-ps5"
    mkdir -p "$p/include" "$p/lib"
    objdir="$out/obj" objlist="$out/objects.txt"
    mkdir -p "$objdir"
    : >"$objlist"
    : >"$out/mkxpz-ps5-warnings.log"
    local common=(-O2 -ffunction-sections -fdata-sections -w -D_THREAD_SAFE)

    # -- OpenAL Soft 1.23.1 with the SDL2 backend (Akeno's SDL audio), CMake with the title's toolchain.
    if [[ ! -f $p/lib/libopenal.a ]]; then
        cat >"$out/ps5-mkxpz.cmake" <<EOF
include("$repo/ps5/cmake/ps5.cmake")
set(SDL2_INCLUDE_DIR "$sdl_inc")
set(SDL2_LIBRARY "$repo/ps5/.deps/ps5/lib/libSDL2.a")
EOF
        cmake -S "$s/openal-soft" -B "$out/build-openal" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$out/ps5-mkxpz.cmake" \
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$p" -DLIBTYPE=STATIC -DALSOFT_DLOPEN=OFF \
            -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_INSTALL_CONFIG=OFF -DALSOFT_INSTALL_HRTF_DATA=OFF \
            -DALSOFT_INSTALL_AMBDEC_PRESETS=OFF -DALSOFT_UPDATE_BUILD_VERSION=OFF -DALSOFT_EAX=OFF \
            -DALSOFT_BACKEND_SDL2=ON -DALSOFT_REQUIRE_SDL2=ON -DALSOFT_BACKEND_PIPEWIRE=OFF -DALSOFT_BACKEND_PULSEAUDIO=OFF \
            -DALSOFT_BACKEND_ALSA=OFF -DALSOFT_BACKEND_OSS=OFF -DALSOFT_BACKEND_SOLARIS=OFF -DALSOFT_BACKEND_SNDIO=OFF \
            -DALSOFT_BACKEND_JACK=OFF -DALSOFT_BACKEND_PORTAUDIO=OFF -DALSOFT_BACKEND_WAVE=OFF -DALSOFT_RTKIT=OFF \
            -DCMAKE_C_FLAGS="-D_THREAD_SAFE" -DCMAKE_CXX_FLAGS="-D_THREAD_SAFE -fexceptions -frtti" \
            >"$out/openal.log" 2>&1 || { tail -30 "$out/openal.log"; exit 1; }
        ninja -C "$out/build-openal" -j"$jobs" install >>"$out/openal.log" 2>&1 || { grep -B2 -A6 'error' "$out/openal.log" | head -40; exit 1; }
    fi

    # -- C libraries compiled directly (configure results written by hand, as easyrpg.sh does).
    # ogg + vorbis + vorbisfile (BSD-3-Clause), from EasyRPG's pinned sources
    mkdir -p "$p/include/ogg"
    cat >"$p/include/ogg/config_types.h" <<'EOF'
#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__
#include <stdint.h>
typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;
#endif
EOF
    local inc_ogg=(-I"$p/include" -I"$ers/ogg/include" -I"$ers/vorbis/include")
    local list=("$ers/ogg/src/bitwise.c" "$ers/ogg/src/framing.c") name
    for name in mdct smallft block envelope window lsp lpc analysis synthesis psy info floor1 floor0 res0 mapping0 \
        registry codebook sharedbook lookup bitrate vorbisfile vorbisenc; do list+=("$ers/vorbis/lib/$name.c"); done
    ps5_compile "$cc" "${common[@]}" "${inc_ogg[@]}" -I"$ers/vorbis/lib" -- "${list[@]}"
    # theora decoder (BSD-3-Clause), for Graphics.play_movie
    list=()
    for name in apiwrapper bitpack decapiwrapper decinfo decode dequant fragment huffdec idct info internal quant state; do
        list+=("$s/theora/lib/$name.c")
    done
    ps5_compile "$cc" "${common[@]}" "${inc_ogg[@]}" -I"$s/theora/include" -- "${list[@]}"
    # pixman (MIT), generic C + SSE2/SSSE3, with the configuration easyrpg.sh writes
    mkdir -p "$p/include/pixman"
    sed -e 's/@PIXMAN_VERSION_MAJOR@/0/' -e 's/@PIXMAN_VERSION_MINOR@/42/' -e 's/@PIXMAN_VERSION_MICRO@/2/' \
        "$ers/pixman/pixman/pixman-version.h.in" >"$p/include/pixman/pixman-version.h"
    printf '#define PACKAGE "pixman"\n#define HAVE_PTHREADS 1\n#define TLS __thread\n#define USE_SSE2 1\n#define USE_SSSE3 1\n#define HAVE_BUILTIN_CLZ 1\n#define SIZEOF_LONG 8\n#define HAVE_POSIX_MEMALIGN 1\n#define HAVE_GETPAGESIZE 1\n' \
        >"$p/include/pixman/config.h"
    cp "$ers/pixman/pixman/pixman.h" "$p/include/pixman/"
    list=()
    for name in access access-accessors bits-image combine32 combine-float conical-gradient edge edge-accessors \
        fast-path filter general glyph gradient-walker image implementation linear-gradient matrix noop \
        radial-gradient region16 region32 solid-fill timer trap utils x86 sse2 ssse3 arm ppc mips; do
        list+=("$ers/pixman/pixman/pixman-$name.c")
    done
    list+=("$ers/pixman/pixman/pixman.c")
    ps5_compile "$cc" "${common[@]}" -DHAVE_CONFIG_H -I"$p/include/pixman" -I"$ers/pixman/pixman" -msse2 -mssse3 -- "${list[@]}"
    # PhysicsFS 3.2.0 (zlib): directories and ZIP only, no CD-ROM listing
    list=()
    for name in physfs physfs_byteorder physfs_unicode physfs_platform_posix physfs_platform_unix \
        physfs_archiver_dir physfs_archiver_unpacked physfs_archiver_zip; do list+=("$s/physfs/src/$name.c"); done
    ps5_compile "$cc" "${common[@]}" -DPHYSFS_NO_CDROM_SUPPORT=1 -DPHYSFS_SUPPORTS_DEFAULT=0 -DPHYSFS_SUPPORTS_ZIP=1 \
        -- "${list[@]}"
    cp "$s/physfs/src/physfs.h" "$p/include/"
    # FreeType 2.13.2 (FTL): the default module set with its own zlib copy
    list=()
    for name in ftsystem ftinit ftdebug ftbase ftbbox ftbdf ftbitmap ftcid ftfstype ftgasp ftglyph ftgxval ftmm ftotval \
        ftpatent ftpfr ftstroke ftsynth fttype1 ftwinfnt; do list+=("$s/freetype/src/base/$name.c"); done
    for name in autofit/autofit truetype/truetype type1/type1 cff/cff cid/type1cid pfr/pfr type42/type42 winfonts/winfnt \
        pcf/pcf bdf/bdf psaux/psaux psnames/psnames pshinter/pshinter sfnt/sfnt smooth/smooth raster/raster sdf/sdf \
        svg/svg gzip/ftgzip lzw/ftlzw; do list+=("$s/freetype/src/$name.c"); done
    ps5_compile "$cc" "${common[@]}" -DFT2_BUILD_LIBRARY -I"$s/freetype/include" -- "${list[@]}"
    # SDL_ttf 2.22.0 (zlib), without HarfBuzz
    ps5_compile "$cc" "${common[@]}" -I"$sdl_inc" -I"$s/freetype/include" -DTTF_USE_HARFBUZZ=0 -- "$s/sdl_ttf/SDL_ttf.c"
    # SDL_image 2.8.2 (zlib): PNG/JPG/BMP/GIF/TGA through stb_image, PNG/JPG saving built in
    list=()
    for name in IMG IMG_bmp IMG_gif IMG_jpg IMG_lbm IMG_pcx IMG_png IMG_pnm IMG_qoi IMG_stb IMG_tga IMG_xcf IMG_xpm IMG_xv \
        IMG_avif IMG_jxl IMG_svg IMG_tif IMG_webp IMG_WIC; do list+=("$s/sdl_image/src/$name.c"); done
    ps5_compile "$cc" "${common[@]}" -I"$sdl_inc" -I"$s/sdl_image/include" -DUSE_STBIMAGE -DLOAD_BMP -DLOAD_GIF -DLOAD_JPG \
        -DLOAD_PNG -DLOAD_TGA -DLOAD_PNM -DLOAD_PCX -DLOAD_QOI -DSDL_IMAGE_SAVE_PNG=1 -DSDL_IMAGE_SAVE_JPG=1 -- "${list[@]}"
    cp "$s/sdl_image/include/SDL_image.h" "$s/sdl_ttf/SDL_ttf.h" "$p/include/"
    # SDL_sound (mkxp-z's fork, zlib): its built-in decoders (WAV, Vorbis, MP3, FLAC, MOD, MIDI, ...)
    list=()
    for name in SDL_sound SDL_sound_aiff SDL_sound_au SDL_sound_flac SDL_sound_midi SDL_sound_modplug SDL_sound_mp3 \
        SDL_sound_raw SDL_sound_shn SDL_sound_voc SDL_sound_vorbis SDL_sound_wav; do list+=("$s/sdl_sound/src/$name.c"); done
    list+=("$s"/sdl_sound/src/timidity/*.c "$s"/sdl_sound/src/libmodplug/*.c)
    ps5_compile "$cc" "${common[@]}" -I"$sdl_inc" -I"$s/sdl_sound/src" -DSOUND_SUPPORTS_COREAUDIO=0 -DMODPLUG_BUILD=1 \
        -DMODPLUG_STATIC=1 -DHAVE_SETENV -DHAVE_SINF -- "${list[@]}"
    cp "$s/sdl_sound/src/SDL_sound.h" "$p/include/"

    # -- mkxp-z itself (Akeno patch: embedded entry, PS5 window and threads, log to akeno.log)
    local m="$s/mkxp-z" gen="$s/mkxp-z/build-ps5"
    mkdir -p "$gen/shader" "$gen/assets"
    local f
    for f in "$m"/shader/*; do
        [[ -f $gen/shader/${f##*/}.xxd ]] || (cd "$gen" && xxd -i "../shader/${f##*/}" >"shader/${f##*/}.xxd")
    done
    for f in icon.png gamecontrollerdb.txt liberation.ttf; do
        [[ -f $gen/assets/$f.xxd ]] || (cd "$gen" && xxd -i "../assets/$f" >"assets/$f.xxd")
    done
    local rb="$out/ruby-build"
    local minc=(-I"$m" -I"$m/src" -I"$m/binding" -I"$gen/shader" -I"$gen/assets")
    local d
    for d in audio crypto display display/gl display/libnsgif display/libnsgif/utils etc filesystem filesystem/ghc input net \
        system util util/sigslot util/sigslot/adapter; do minc+=(-I"$m/src/$d"); done
    minc+=(-I"$p/include" -I"$p/include/AL" -I"$p/include/pixman" -I"$sdl_inc" -I"$ers/ogg/include" -I"$ers/vorbis/include"
        -I"$s/theora/include" -I"$out/src/ruby/include" -I"$rb/.ext/include/x86_64-freebsd13" -I"$out/zlib/include"
        -I"$native/src/play/mkxpz" -I"$native/src/play/mkxpz/include")
    local mdefs=(-DMKXPZ_BUILD_MESON '-DMKXPZ_VERSION="2.4.2"' -DHAVE_NANOSLEEP -DMKXPZ_INIT_GL_LATER -DMKXPZ_ALCDEVICE=ALCdevice
        -DAL_LIBTYPE_STATIC -DWORKDIR_CURRENT -DAKENO_MKXPZ_EMBED=1 -fdeclspec)
    list=()
    # (src/meson.build has CRLF line ends)
    while read -r f; do list+=("$m/$f"); done < <(tr -d "\r" <"$m/src/meson.build" | sed -n "s/^ *'\([a-z/_A-Z-]*\.cpp\)',\?$/src\/\1/p"
        tr -d "\r" <"$m/binding/meson.build" | sed -n "s/^ *'\([a-z_-]*\.cpp\)',\?$/binding\/\1/p")
    ps5_compile "$cxx" "${common[@]}" -std=c++17 -fexceptions -frtti "${mdefs[@]}" "${minc[@]}" -- "${list[@]}"
    ps5_compile "$cc" "${common[@]}" "${mdefs[@]}" "${minc[@]}" -- "$m/src/theoraplay/theoraplay.c" \
        "$m/src/display/libnsgif/libnsgif.c" "$m/src/display/libnsgif/lzw.c"
    # Akeno's side inside the object: text-encoding stand-ins (uchardet/iconv), name resolution stubs
    ps5_compile "$cc" -O2 -Wall -ffunction-sections -fdata-sections -I"$native/src/play/mkxpz/include" -- \
        "$native/src/play/mkxpz/akeno_mkxpz_text.c" "$native/src/play/mkxpz/akeno_mkxpz_net.c" "$native/src/play/mkxpz/akeno_mkxpz_tls.c"

    # -- the Ruby parts of the standard library RGSS games and the built-in extensions use (.rb files,
    # Ruby licence/BSD-2-Clause), for assets/mkxpz/ruby (mkxp.json "rubyLoadpath")
    local rl="$out/rubylib" rs="$out/src/ruby"
    rm -rf "$rl" && mkdir -p "$rl"
    for f in set ostruct fileutils pp prettyprint tsort observer singleton forwardable delegate time base64 abbrev \
        English benchmark timeout shellwords find securerandom erb weakref; do
        [[ -f $rs/lib/$f.rb ]] && cp "$rs/lib/$f.rb" "$rl/"
    done
    for d in forwardable random erb; do [[ -d $rs/lib/$d ]] && cp -r "$rs/lib/$d" "$rl/"; done
    find "$rl" -name '*.gemspec' -delete
    for d in json date digest monitor pathname; do cp -r "$rs/ext/$d/lib/." "$rl/"; done
    cp "$rs/BSDL" "$rs/COPYING" "$rl/"

    # -- one object: the compiled pieces, OpenAL, Ruby (+extensions), zlib; only the entry stays global
    local merged="$out/mkxpz-merged.o" lib="$out/libakeno-mkxpz.a"
    ld.lld-18 -r -o "$out/mkxpz-pre.o" $(cat "$objlist") --whole-archive "$p/lib/libopenal.a" "$out/libruby-full.a" \
        --no-whole-archive "$out/zlib/lib/libz.a" "$out/libakeno-ruby-shims.a" 2>"$out/merge.log" ||
        { head -20 "$out/merge.log"; exit 1; }
    # Ending the process is not mkxp-z's or Ruby's business in play mode: exit/abort go to Akeno
    # (akeno_mkxpz.h, defined in mkxpz_backend.cpp). lstat/access stay libc imports: ps5-link wraps
    # them for the whole eboot (ps5/runtime/sandbox.c, stat() when play mode is refused).
    # Then every definition local except the entry points.
    llvm-objcopy-18 --redefine-sym exit=akeno_mkxpz_exit --redefine-sym _exit=akeno_mkxpz_exit \
        --redefine-sym _Exit=akeno_mkxpz_exit --redefine-sym abort=akeno_mkxpz_abort \
        -G akeno_mkxpz_main -G akeno_mkxpz_version "$out/mkxpz-pre.o" "$merged"
    rm -f "$lib" && llvm-ar-18 rcs "$lib" "$merged"
    local undefined
    undefined=$(llvm-nm-18 -u "$merged" | awk '{print $2}' | grep -c .)
    echo "mkxp-z (PS5): $lib ($(du -h "$merged" | cut -f1), $(wc -l <"$objlist") objects + OpenAL + Ruby, $undefined imports)"
}

case ${1:-} in
fetch) fetch ;;
host) fetch; build_host ;;
ps5-ruby) fetch; build_ps5_ruby ;;
ps5) fetch; build_ps5 ;;
test) bash "$native/tests/mkxpz/run.sh" "$native/build/host/akeno" ;;
*) echo "usage: $0 fetch|host|ps5-ruby|ps5|test" >&2; exit 2 ;;
esac
