#!/usr/bin/env bash
# Akeno Gaming Hub - Ren'Py 7 runtime: Ren'Py 7.8.7 (MIT) on CPython 2.7.18 (PSF) with pygame_sdl2 (zlib/LGPL),
# for Ren'Py 6.99 and 7.x games (Doki Doki Literature Club is 6.99.12). The recipe is adapted from Dulcamara
# (github.com/Oliv3rmoon/Dulcamara, tools/build-renpy7.sh and tools/renpy7/ps5.sh, GPL-3.0-or-later, by
# BlackBearReloaded): the same pins, CPython patches, Setup.local and wheel list (native/tools/renpy7/), with Akeno's
# toolchain (ps5/tools/ps5-cc) instead of PacBrew and Akeno's SDL2 port instead of a libretro frontend.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tools/renpy7.sh fetch        pinned sources and archives into native/build/renpy7/src
#   native/tools/renpy7.sh host         CPython 2.7 for this PC, Cython 0.29.32, pygame_sdl2's and Ren'Py's modules
#                                       as C (gen-static), the engine folder (renpy7/) and the host test binary
#   native/tools/renpy7.sh ps5-deps     zlib, bzip2, libpng, libjpeg-turbo, libwebp, FreeType, HarfBuzz, FriBidi,
#                                       SDL2_image, FFmpeg 4.3.1 (LGPL decoders) for x86_64-sie-ps5
#   native/tools/renpy7.sh ps5-python   CPython 2.7.18 for the PS5 (libpython2.7.a)
#   native/tools/renpy7.sh ps5          all of the above plus the modules for the PS5 -> libakeno-renpy7.a and a
#                                       link check of an embedding test program (ps5-link + check-module.py)
#   native/tools/renpy7.sh test         plays Ren'Py 7's "The Question" headless-ish through the host binary
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/.." && pwd)
repo=$(cd "$native/.." && pwd)
root="$native/build/renpy7"
src="$root/src"
dl="$root/downloads"
host="$root/host"
ps5="$root/ps5"
recipes="$here/renpy7"
jobs=${BUILD_JOBS:-2}

renpy_version=7.8.7.25031702
renpy_version_name="Straight on Till Morning"
python_version=2.7.18

# git pins: name url ref commit
pins=(
    "renpy7 https://github.com/renpy/renpy 7.8.7.25031702 b38cc6a5018edc7da3f201c33f46de666a64f3cd"
    "pygame_sdl2 https://github.com/renpy/pygame_sdl2 fix-7 567424fe7f4c391dda1431c4e7e3e9db44353838"
    "cpython2 https://github.com/python/cpython v2.7.18 8d21aa21f2cbc6d50aab3f420bb23be1d081dac4"
    "ffmpeg https://github.com/FFmpeg/FFmpeg n4.3.1 6b6b9e593dd4d3aaf75f48d40a13ef03bdef9fdb"
    "libpng https://github.com/pnggroup/libpng v1.6.43 ed217e3e601d8e462f7fd1e04bed43ac42212429"
    "libwebp https://github.com/webmproject/libwebp v1.3.2 ca332209cb5567c9b249c86788cb2dbf8847e760"
    "freetype https://github.com/freetype/freetype VER-2-13-2 920c5502cc3ddda88f6c7d85ee834ac611bb11cc"
)
# release archives: file sha256 url
archives=(
    "bzip2-1.0.8.tar.gz db106b740252669664fd8f3a1c69fe7f689d5cd4b132f82ba82b9afba27627df https://gitlab.com/bzip2/bzip2/-/archive/bzip2-1.0.8/bzip2-bzip2-1.0.8.tar.gz"
    "libjpeg-turbo-3.0.2.tar.gz c2ce515a78d91b09023773ef2770d6b0df77d674e144de80d63e0389b3a15ca6 https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.0.2/libjpeg-turbo-3.0.2.tar.gz"
    "harfbuzz-8.3.0.tar.xz 109501eaeb8bde3eadb25fab4164e993fbace29c3d775bcaa1c1e58e2f15f847 https://github.com/harfbuzz/harfbuzz/releases/download/8.3.0/harfbuzz-8.3.0.tar.xz"
    "fribidi-1.0.13.tar.xz 7fa16c80c81bd622f7b198d31356da139cc318a63fc7761217af4130903f54a2 https://github.com/fribidi/fribidi/releases/download/v1.0.13/fribidi-1.0.13.tar.xz"
    "SDL2_image-2.8.2.tar.gz 8f486bbfbcf8464dd58c9e5d93394ab0255ce68b51c5a966a918244820a76ddc https://github.com/libsdl-org/SDL_image/releases/download/release-2.8.2/SDL2_image-2.8.2.tar.gz"
)

log() { echo "==> [renpy7] $*"; }
fail() { echo "renpy7: $1 failed; end of $2:" >&2; tail -40 "$2" >&2; exit 1; }
sha256() { sha256sum "$1" | cut -d' ' -f1; }

fetch_git() {
    local name=$1 url=$2 ref=$3 commit=$4 got
    [[ -f $src/$name/.akeno-$commit ]] && return 0
    rm -rf "$src/$name"
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$ref" "$url" "$src/$name"
    got=$(git -C "$src/$name" rev-parse HEAD)
    if [[ $commit == - ]]; then
        echo "  $name $ref is $got (record it as the pin)"
    elif [[ $got != "$commit" ]]; then
        echo "$name: $ref is $got, pinned $commit" >&2
        exit 1
    fi
    touch "$src/$name/.akeno-$commit"
    echo "  $name $ref ($got)"
}

# fetch_file <file> <sha256 or -> <url>: "-" prints the hash to record
fetch_file() {
    local file=$1 hash=$2 url=$3
    mkdir -p "$dl"
    if [[ ! -f $dl/$file ]]; then
        curl -fsSL --retry 3 "$url" -o "$dl/$file.part"
        mv "$dl/$file.part" "$dl/$file"
    fi
    local got
    got=$(sha256 "$dl/$file")
    if [[ $hash == - ]]; then
        echo "  $file sha256 $got (record it as the pin)"
    elif [[ $got != "$hash" ]]; then
        echo "$file: sha256 $got, pinned $hash" >&2
        exit 1
    fi
}

# Python wheels/sdists from PyPI (native/tools/renpy7/wheels.txt, Dulcamara's list)
fetch_wheels() {
    local kind hash url rest
    while read -r kind hash url rest; do
        [[ -z $kind || $kind == \#* ]] && continue
        fetch_file "${url##*/}" "$hash" "$url"
    done <"$recipes/wheels.txt"
}

fetch() {
    mkdir -p "$src"
    local pin a
    for pin in "${pins[@]}"; do
        # shellcheck disable=SC2086
        fetch_git $pin
    done
    for a in "${archives[@]}"; do
        # shellcheck disable=SC2086
        fetch_file $a
    done
    fetch_wheels
}

case ${1:-} in
fetch) fetch ;;
*)
    if [[ -f $here/renpy7/stages.sh ]]; then
        # shellcheck source=renpy7/stages.sh
        source "$here/renpy7/stages.sh"
        main "$@"
    else
        echo "usage: $0 fetch|host|ps5-deps|ps5-python|ps5|test" >&2
        exit 2
    fi
    ;;
esac
