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

case ${1:-} in
fetch) fetch ;;
host) fetch; build_host ;;
ps5-ruby) fetch; build_ps5_ruby ;;
test) bash "$native/tests/mkxpz/run.sh" "$native/build/host/akeno" ;;
*) echo "usage: $0 fetch|host|ps5-ruby|test" >&2; exit 2 ;;
esac
