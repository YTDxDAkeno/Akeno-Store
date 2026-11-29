#!/usr/bin/env bash
# Akeno Gaming Hub - QuickJS-ng (MIT) for the HTML5 runtime, pinned by commit.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/quickjs.sh fetch              clone v0.10.1 into build/quickjs/src
#   tools/quickjs.sh host               build/quickjs/host/libakeno-quickjs.a with the system clang
#   tools/quickjs.sh ps5 <cc>           build/quickjs/ps5/libakeno-quickjs.a with the PS5 cross compiler
#
# QuickJS is a bytecode interpreter: no JIT, no writable+executable pages, which is what a
# PS5 homebrew title can rely on (see docs/runtimes/html5.md).
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
url=https://github.com/quickjs-ng/quickjs
tag=v0.10.1
commit=3c9afc9943323ee9c7dbd123c0cd991448f4b6c2
src=$here/build/quickjs/src
sources=(cutils.c libregexp.c libunicode.c quickjs.c xsum.c)

fetch() {
    if [[ -f $src/quickjs.c ]] && [[ $(git -C "$src" rev-parse HEAD 2>/dev/null) == "$commit" ]]; then
        return
    fi
    rm -rf "$src"
    mkdir -p "$(dirname "$src")"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" "$url" "$src"
    [[ $(git -C "$src" rev-parse HEAD) == "$commit" ]] || { echo "quickjs: unexpected commit" >&2; exit 1; }
}

build() {
    local platform=$1 cc=$2
    shift 2
    local out=$here/build/quickjs/$platform
    local lib=$out/libakeno-quickjs.a
    if [[ -f $lib && $lib -nt $0 ]]; then
        echo "quickjs $platform: up to date ($lib)"
        return
    fi
    mkdir -p "$out/obj"
    local objects=()
    for file in "${sources[@]}"; do
        "$cc" -std=gnu11 -O2 -fno-strict-aliasing -D_GNU_SOURCE -w "$@" -c "$src/$file" -o "$out/obj/${file%.c}.o"
        objects+=("$out/obj/${file%.c}.o")
    done
    rm -f "$lib"
    ${AR:-ar} rcs "$lib" "${objects[@]}"
    echo "quickjs $platform: $lib"
}

case ${1:-} in
fetch) fetch ;;
host) fetch; build host "${CC:-clang}" -g ;;
ps5) fetch; build ps5 "$2" -ffunction-sections -fdata-sections ;;
*) echo "usage: $0 fetch|host|ps5 <cc>" >&2; exit 2 ;;
esac
