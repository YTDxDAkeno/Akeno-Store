#!/usr/bin/env bash
# Akeno Gaming Hub - the integrated Linux x86-64 runtime (ELF loader + Linux ABI after PokeMMO Prospero).
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/linux-runtime.sh host             native/build/linux/host/libakeno-linux.a and the test runner akeno-linux-run
#   native/tools/linux-runtime.sh ps5 <cc> <zlib>  native/build/linux/ps5/libakeno-linux.a for the PS5 title
#   native/tools/linux-runtime.sh check            compare the vendored loader with PokeMMO Prospero at the pinned commit
#   native/tools/linux-runtime.sh adapters <cc> <gl-prefix> [host|ps5]
#                                                  PokeMMO's SDL3/EGL/GLX/GTK adapters (need OpenGL: ps5-opengl on the PS5)
#
# The generic loader lives in src/play/linux/loader (vendored, see its README). The GL adapters are not changed by Akeno and
# cannot be built without OpenGL, so they are fetched at the pinned commit only when a GL prefix is given.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
loader="$native/src/play/linux/loader"
glue="$native/src/play/linux"
root="$native/build/linux"
upstream_url=https://github.com/Shabbypenguin/PokeMMO-Prospero
upstream_commit=aa3ff9ca72342a1081bb1880f53ecb2377fc5b97
jobs=${BUILD_JOBS:-2}

sources() {
    ls "$loader"/src/*.c
    echo "$glue/platform_akeno.c"
    echo "$glue/run_akeno.c"
}

# cxx_runtime <out dir>: the GCC C++ runtime (libstdc++.so.6, libgcc_s.so.1) of this x86-64 Linux build machine, unmodified,
# as PokeMMO Prospero ships it (scripts/runtime-libs.sh): the guest's /lib. GPL-3.0 with the GCC Runtime Library Exception.
cxx_runtime() {
    local out=$1 compiler=${GUEST_CC:-gcc}
    mkdir -p "$out"
    for library in libstdc++.so.6 libgcc_s.so.1; do
        local source
        source=$(readlink -f "$("$compiler" -print-file-name="$library" 2>/dev/null)" 2>/dev/null || true)
        [[ -s $source ]] || source=$(readlink -f "/usr/lib/x86_64-linux-gnu/$library" 2>/dev/null || true)
        [[ -s $source ]] || { echo "  (no $library on this machine: Linux games must bring their own C++ runtime)"; return 0; }
        cp "$source" "$out/$library"
    done
    local version
    version=$(dpkg-query -W -f='${Package} ${Version}\n' libstdc++6 libgcc-s1 2>/dev/null | tr '\n' ';' || true)
    printf 'libstdc++.so.6 and libgcc_s.so.1: unmodified binaries of the build machine (%s).\nCopyright Free Software Foundation, Inc. GPL-3.0 with the GCC Runtime Library Exception 3.1.\nSource: https://gcc.gnu.org/ (distribution packages: their gcc source package).\n' \
        "${version:-unknown}" >"$out/NOTICE.txt"
}

# compile <cc> <out dir> <flags...>: every source into <out dir>/obj, then the archive.
compile() {
    local cc=$1 out=$2
    shift 2
    mkdir -p "$out/obj"
    local objects=() pids=()
    for source in $(sources); do
        local object="$out/obj/$(basename "${source%.c}").o"
        objects+=("$object")
        if [[ ! -f $object || $source -nt $object || -n $(find "$loader/include" "$glue" -name '*.h' -newer "$object" -print -quit) ]]; then
            "$cc" "$@" -I"$loader/include" -I"$glue" -c "$source" -o "$object" &
            pids+=($!)
            if (( ${#pids[@]} >= jobs )); then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
        fi
    done
    for pid in "${pids[@]}"; do wait "$pid"; done
    rm -f "$out/libakeno-linux.a"
    ar rcs "$out/libakeno-linux.a" "${objects[@]}"
}

fetch_upstream() {
    local dir="$root/upstream"
    if [[ -d $dir/.git ]] && [[ $(git -C "$dir" rev-parse HEAD) == "$upstream_commit" ]]; then return; fi
    rm -rf "$dir"
    git -c advice.detachedHead=false clone -q "$upstream_url" "$dir"
    git -C "$dir" checkout -q "$upstream_commit"
    [[ $(git -C "$dir" rev-parse HEAD) == "$upstream_commit" ]] || { echo "PokeMMO Prospero: commit mismatch" >&2; exit 1; }
}

case ${1:-} in
host)
    cc=${CC:-clang}
    out="$root/host"
    flags=(-std=gnu11 -O1 -g -fno-omit-frame-pointer -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -D_GNU_SOURCE -pthread)
    compile "$cc" "$out" "${flags[@]}"
    "$cc" "${flags[@]}" -I"$loader/include" -I"$glue" "$glue/run_host.c" "$out/libakeno-linux.a" -lz -lm -pthread -o "$out/akeno-linux-run"
    cxx_runtime "$out/lib"
    echo "  $out/libakeno-linux.a, $out/akeno-linux-run, $out/lib"
    ;;
ps5)
    [[ $# -ge 3 ]] || { echo "usage: $0 ps5 <cc> <zlib include dir>" >&2; exit 2; }
    cc=$2 zlib=$3
    out="$root/ps5"
    compile "$cc" "$out" -std=gnu11 -O2 -ffunction-sections -fdata-sections -Wall -Wno-unused-parameter -Wno-missing-field-initializers \
        -I"$zlib"
    cxx_runtime "$out/lib"
    echo "  $out/libakeno-linux.a, $out/lib (the title's assets/linux/lib)"
    ;;
check)
    fetch_upstream
    status=0
    for file in "$loader"/src/*.c "$loader"/include/*.h; do
        name=$(basename "$file")
        kind=$([[ $file == *.c ]] && echo src || echo include)
        theirs="$root/upstream/loader/$kind/$name"
        if [[ ! -f $theirs ]]; then
            echo "  new      $kind/$name"
        elif cmp -s "$file" "$theirs"; then
            echo "  same     $kind/$name"
        else
            echo "  changed  $kind/$name ($(diff "$theirs" "$file" | grep -c '^[<>]') lines)"
            grep -q "Akeno changes" "$file" || { echo "    no 'Akeno changes' note in $name" >&2; status=1; }
        fi
    done
    exit $status
    ;;
adapters)
    [[ $# -ge 3 ]] || { echo "usage: $0 adapters <cc> <gl prefix with include/EGL, include/GL> [host|ps5]" >&2; exit 2; }
    cc=$2 gl=$3 target=${4:-ps5}
    [[ -f $gl/include/EGL/egl.h && -f $gl/include/GL/gl.h ]] || { echo "$gl: no EGL/GL headers" >&2; exit 2; }
    fetch_upstream
    out="$root/$target-gl"
    mkdir -p "$out/obj"
    up="$root/upstream/loader"
    objects=()
    for name in linux_sdl linux_sdl_cursor linux_sdl_events linux_sdl_input linux_sdl_io linux_sdl_keys linux_gtk linux_file_picker \
        picker_font osk link_box overlay overlay_assets qrcodegen; do
        # The upstream headers of the adapters, with Akeno's core headers first (same interfaces, Akeno additions).
        "$cc" -std=gnu11 -O2 -Wall -Wno-unused-parameter -D_GNU_SOURCE -I"$loader/include" -I"$up/include" -I"$gl/include" \
            -c "$up/src/$name.c" -o "$out/obj/$name.o"
        objects+=("$out/obj/$name.o")
    done
    rm -f "$out/libakeno-linux-gl.a"
    ar rcs "$out/libakeno-linux-gl.a" "${objects[@]}"
    echo "  $out/libakeno-linux-gl.a (link with the GL prefix's libEGL/libGL)"
    ;;
*)
    sed -n '4,12p' "$0"
    exit 2
    ;;
esac
