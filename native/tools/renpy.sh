#!/usr/bin/env bash
# Akeno Gaming Hub - Ren'Py runtime: Ren'Py 8 (MIT) on CPython 3.12 (PSF). Ren'Py 8.5 carries its
# pygame_sdl2 fork as renpy.pygame (zlib/LGPL) in its own tree.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/renpy.sh fetch       pinned sources into native/build/renpy/src
#   native/tools/renpy.sh host        Ren'Py's Cython modules (renpy.pygame included) for the host's Python 3.12
#                                     (venv in native/build/renpy/host; system SDL2, FFmpeg, FreeType,
#                                     HarfBuzz, FriBidi, assimp)
#   native/tools/renpy.sh test        plays "The Question" (Ren'Py's own sample game, in the pinned source)
#                                     through akeno --play under Xvfb
#   native/tools/renpy.sh ps5-python  CPython 3.12 statically for x86_64-sie-ps5 (see docs/runtimes/renpy.md)
#
# Ren'Py has no software renderer: on the PS5 it waits for SDL with the GL driver from ps5-opengl.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
repo=$(cd "$native/.." && pwd)
root="$native/build/renpy"
src="$root/src"
jobs=${BUILD_JOBS:-2}

# name url ref commit
pins=(
    "renpy https://github.com/renpy/renpy 8.5.3.26051504 39895c1e017f0b36ffea2447d97eccd69d76ee1c"
    "cpython https://github.com/python/cpython v3.12.12 4a5632fbf9bf59477c540e3f53fa7cdbeea3e3f5"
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
    local venv="$root/host/venv" tree="$src/renpy" python="$root/host/python"
    for module in libavformat libavcodec libswresample libswscale harfbuzz freetype2 fribidi sdl2 SDL2_image assimp; do
        pkg-config --exists "$module" || { echo "missing host package for $module (see docs/runtimes/renpy.md)" >&2; exit 1; }
    done
    # Ren'Py 8.5 needs Python >=3.12.8 (reprlib.Repr._lookup and more); distributions often carry an older
    # 3.12, so the host gets the pinned CPython 3.12.12 - the same version the PS5 build uses.
    if [[ ! -x $python/bin/python3.12 ]]; then
        mkdir -p "$root/build-cpython-host"
        (cd "$root/build-cpython-host" && "$src/cpython/configure" -q --prefix="$python" --without-ensurepip \
            >"$root/cpython-host.log" 2>&1 && make -j"$jobs" >>"$root/cpython-host.log" 2>&1 &&
            make install >>"$root/cpython-host.log" 2>&1) || { tail -30 "$root/cpython-host.log"; exit 1; }
    fi
    [[ -x $venv/bin/python ]] && [[ $("$venv/bin/python" -c 'import sys; print(sys.version_info[:3] >= (3, 12, 8))') == True ]] ||
        { rm -rf "$venv"; "$python/bin/python3.12" -m venv "$venv"; } # pip from CPython's bundled wheel
    # Modules built against Ubuntu's Python are of no use with the pinned one.
    [[ -f $root/host/.python-$("$venv/bin/python" -c 'import platform; print(platform.python_version())') ]] || {
        rm -rf "$tree/tmp/build" && find "$tree/renpy" -name '*.cpython-*.so' -delete
        touch "$root/host/.python-$("$venv/bin/python" -c 'import platform; print(platform.python_version())')"; }
    "$venv/bin/pip" install -q future six pefile requests ecdsa rsa setuptools "cython>=3.0,<3.2" >"$root/host-pip.log" 2>&1 ||
        { tail -20 "$root/host-pip.log"; exit 1; }
    # Ren'Py's own run.sh build: modules in place, vc_version.py generated.
    (cd "$tree" && RENPY_CYTHON=cython PATH="$venv/bin:$PATH" "$venv/bin/python" setup.py --quiet build_ext \
        -b tmp/build/lib.akeno -t tmp/build/tmp.akeno --inplace -j "$jobs") >"$root/host-build.log" 2>&1 ||
        { grep -m5 -B2 -A8 -i "error" "$root/host-build.log"; exit 1; }
    # vc_version.py for the pinned release: distribute.py derives it from the git branch, which a tag
    # checkout does not have (it would claim the main branch's 8.6.0). Not official: Akeno builds it.
    local version
    read -r _ _ version _ <<<"${pins[0]}" # the renpy pin's tag, e.g. 8.5.3.26051504
    printf "branch = 'fix'\nnightly = False\nofficial = False\nversion = '%s'\nversion_name = 'We Can Go to the Moon'\n" \
        "$version" >"$tree/renpy/vc_version.py"
    echo "renpy: $tree/renpy.py with $venv/bin/python"
}

# ---- PS5 stage 1: CPython 3.12.12 as a static library for x86_64-sie-ps5 (libpython3.12.a), the interpreter
# Ren'Py 8 runs on. The PS5 libc is FreeBSD's, so configure runs as --host=x86_64-pc-freebsd13 (as the Ruby
# stage in tools/mkxpz.sh); CPython only accepts Linux, Cygwin, VxWorks and WASM as cross hosts, so a private
# copy of the generated configure gets a FreeBSD case. No subprocess/fork, no dlopen, no IPv6 lookups;
# answers configure cannot test when cross-compiling are cache variables. Then a link + module check of an
# embedding test program; libc gaps go to src/play/renpy/ps5_python_shims.c.
build_ps5_python() {
    local out="$native/build/renpy-ps5" cc="$repo/ps5/tools/ps5-cc" python="$root/host/python/bin/python3.12"
    [[ -x $cc ]] || { echo "ps5/tools/ps5-cc missing" >&2; exit 1; }
    [[ -x $python ]] || { echo "build the host Python first: native/tools/renpy.sh host" >&2; exit 1; }
    if [[ ! -f $out/cpython/.akeno-patched ]]; then
        rm -rf "$out/cpython" && mkdir -p "$out" && cp -a "$src/cpython" "$out/cpython"
        python3 -I "$here/renpy-cpython-cross.py" "$out/cpython/configure"
        touch "$out/cpython/.akeno-patched"
    fi
    mkdir -p "$out/build"
    if [[ ! -f $out/build/Makefile ]]; then
        (cd "$out/build" && CC="$cc" CXX="$repo/ps5/tools/ps5-c++" AR=llvm-ar-18 RANLIB=llvm-ranlib-18 READELF=llvm-readelf-18 \
            CFLAGS="-O2 -ffunction-sections -fdata-sections" \
            ac_cv_file__dev_ptmx=no ac_cv_file__dev_ptc=no ac_cv_buggy_getaddrinfo=no \
            ac_cv_func_fork=no ac_cv_func_fork1=no ac_cv_func_vfork=no ac_cv_func_forkpty=no ac_cv_func_openpty=no \
            ac_cv_func_dlopen=no ac_cv_lib_dl_dlopen=no ac_cv_func_posix_spawn=no ac_cv_func_posix_spawnp=no \
            ac_cv_func_timegm=yes ac_cv_func_system=no ac_cv_func_execv=no ac_cv_func_sem_open=no ac_cv_func_sem_unlink=no \
            "$out/cpython/configure" -q --host=x86_64-pc-freebsd13 --build=x86_64-pc-linux-gnu \
            --with-build-python="$python" --prefix=/app0/python --disable-shared --disable-ipv6 \
            --without-ensurepip --disable-test-modules --without-doc-strings --with-pymalloc \
            >"$out/configure.log" 2>&1) || { tail -30 "$out/configure.log"; exit 1; }
    fi
    make -C "$out/build" -j"$jobs" libpython3.12.a >"$out/make.log" 2>&1 ||
        { grep 'error:' "$out/make.log" | sort -u | head -20; exit 1; }
    local shims="$native/src/play/renpy/ps5_python_shims.c"
    "$cc" -O2 -Wall -c "$shims" -o "$out/ps5_python_shims.o"
    "$cc" -O2 -I"$out/cpython/Include" -I"$out/build" -c "$native/tests/renpy/python_ps5_link.c" -o "$out/python_ps5_link.o"
    "$repo/ps5/tools/ps5-link" "$out/python_ps5_link.o" "$out/ps5_python_shims.o" "$out/build/libpython3.12.a" \
        -o "$out/python_ps5_link.elf" >"$out/link.log" 2>&1 ||
        { grep -o "undefined symbol: [^ ]*" "$out/link.log" | sort -u | head -60; exit 1; }
    python3 -I "$repo/ps5/tools/check-module.py" "$out/python_ps5_link.elf"
    echo "CPython (PS5): $out/build/libpython3.12.a (links: $out/python_ps5_link.elf)"
}

case ${1:-} in
fetch) fetch ;;
ps5-python) fetch; build_ps5_python ;;
host) fetch; build_host ;;
test) bash "$native/tests/renpy/run.sh" "$native/build/host/akeno" ;;
*) echo "usage: $0 fetch|host|test|ps5-python" >&2; exit 2 ;;
esac
