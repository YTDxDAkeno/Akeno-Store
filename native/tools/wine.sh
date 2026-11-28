#!/usr/bin/env bash
# Akeno Gaming Hub - the Windows runtime's title side (Wine host from Prospero Win, LGPL-2.1-or-later).
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/wine.sh fetch                    pinned Prospero Win sources into native/build/wine/src
#   native/tools/wine.sh sources                  print the portable sources the host check compiles
#   native/tools/wine.sh ps5 <cc> <lld>           libakeno-wine.a and the AGC import stubs for the PS5 title
#
# Wine itself (ntdll.prx and the other PRX modules, the PE modules, Zink) is not built here: it
# is the shared runtime component "wine", downloaded once from Prospero Win's release in the
# signed ProsperoStore catalog (src/play/components.cpp). What is built here is the title's
# side of Wine's PS5 drivers, which those PRX modules call: VideoOut, DualSense, AudioOut, USB
# keyboard/mouse, on-screen keyboard, the PRX loader and the start sequence. Its interfaces
# must be the ones the release was built with, so the sources are those of the release tag.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
root="$native/build/wine"
src="$root/src/prospero-win"
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

# Prospero Win v0.3.0: the release in the signed ProsperoStore catalog (PPSA99995, 0.3.0).
pw_url=https://github.com/mpereiraesaa/prospero-win
pw_tag=v0.3.0
pw_commit=404cac6ebbb236d2486d2796fd28b9bd39f2caa6

# The title-side modules of Prospero Win's native/wine64_main.c (tools/build_native.sh at the
# tag), without the launcher, the /data helper and elevation client (pw_data_mount,
# pw_lapy_elevation), the unattended script mode's driver and the ps5log client
# (pw_diagnostics, ps5log/): Akeno has its own hub and log.
portable=(src/pw_result.c src/pw_wine_launch.c src/pw_app_profile.c src/pw_game_profile.c)
title=(
    "${portable[@]}"
    src/pw_wine_start.c src/pw_prefix_temp.c src/pw_present.c src/pw_pad.c src/pw_game_menu.c src/pw_osk.c
    src/pw_hid.c src/pw_spinner.c src/pw_script_input.c src/pw_tsc_calibrate.c
    native/pw_audio_ps5.c native/pw_pad_ps5.c native/pw_agc_ps5.c native/pw_agc_submit_lifecycle.c
    native/pw_videoout_ps5.c native/pw_wine_display.c native/pw_hid_ps5.c native/pw_osk_ps5.c
    native/pw_wine_prefix.c
    wine/ps5/pw_wine_prx.c
)

fetch() {
    if [[ -d $src/.git ]] && [[ $(git -C "$src" rev-parse HEAD) == "$pw_commit" ]]; then
        return
    fi
    rm -rf "$src"
    mkdir -p "$(dirname "$src")"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$pw_tag" "$pw_url" "$src"
    local got
    got=$(git -C "$src" rev-parse HEAD)
    [[ $got == "$pw_commit" ]] || { echo "prospero-win: expected $pw_commit, got $got" >&2; exit 1; }
    echo "  prospero-win $pw_tag ($pw_commit)"
}

build_ps5() {
    local cc=$1 lld=$2
    local out="$root/ps5"
    local objdir="$out/obj"
    mkdir -p "$objdir" "$out/stubs"
    local flags=(-std=gnu11 -O2 -ffunction-sections -fdata-sections -w -I"$src/include" -I"$src/src" -I"$src/native"
        -I"$src/wine/ps5")
    local objects=() pids=() source object
    for source in "${title[@]/#/$src/}" "$native/src/play/windows/akeno_wine.c"; do
        object="$objdir/$(echo "${source#"$native"/}" | tr '/' '_').o"
        objects+=("$object")
        if [[ ! -f $object || $source -nt $object || $native/src/play/windows/akeno_wine.h -nt $object ]]; then
            "$cc" "${flags[@]}" -c "$source" -o "$object" &
            pids+=($!)
            if ((${#pids[@]} >= jobs)); then
                wait "${pids[0]}" || exit 1
                pids=("${pids[@]:1}")
            fi
        fi
    done
    for pid in "${pids[@]}"; do wait "$pid" || exit 1; done
    rm -f "$out/libakeno-wine.a"
    ar rcs "$out/libakeno-wine.a" "${objects[@]}"
    # VideoOut flips through AGC, whose system modules the payload SDK has no stubs for:
    # link-only facades that name the imports (Prospero Win's native/stubs, LGPL-2.1+).
    local name
    for name in libSceAgc libSceAgcDriver; do
        "$cc" -std=gnu11 -O2 -fPIC -w -c "$src/native/stubs/$name.c" -o "$objdir/$name-import.o"
        "$lld" --shared -soname "$name.prx" -o "$out/stubs/$name.so" "$objdir/$name-import.o"
    done
    echo "$out/libakeno-wine.a: ${#objects[@]} objects, stubs: $(ls "$out/stubs" | tr '\n' ' ')"
}

case ${1:-} in
fetch) fetch ;;
sources)
    fetch >&2
    printf '%s\n' "${portable[@]/#/$src/}"
    ;;
ps5)
    [[ $# -ge 3 ]] || { echo "usage: $0 ps5 <cc> <prospero-lld>" >&2; exit 2; }
    fetch
    build_ps5 "$2" "$3"
    ;;
*)
    echo "usage: $0 fetch|sources|ps5 ..." >&2
    exit 2
    ;;
esac
