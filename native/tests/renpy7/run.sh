#!/usr/bin/env bash
# Akeno Gaming Hub - host test of the Ren'Py 7 runtime (Ren'Py 7.8.7, CPython 2.7.18) through Akeno's play mode.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tests/renpy7/run.sh [akeno binary]   (build: native/tools/renpy7.sh host, make -C native app RENPY7=1)
#
# Plays "The Question" (Ren'Py's own sample game, MIT, in the pinned Ren'Py 7 source tree), marked as a Ren'Py
# 6.99.12 game (renpy/__init__.py with version_tuple, as Doki Doki Literature Club ships it), so that Akeno's version
# selection must pick Ren'Py 7. The profile's arguments run Ren'Py's test runner with akeno_test.rpy: simulated
# clicks, not a person. Passes when the marker file is in the profile's saves folder (--savedir).
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/../.." && pwd)
akeno=${1:-$native/build/host-renpy7/akeno}
sample="$native/build/renpy7/src/renpy7/the_question"
[[ -d $sample/game ]] || { echo "the_question missing: native/tools/renpy7.sh fetch" >&2; exit 1; }
[[ -x $akeno ]] || { echo "$akeno missing: make -C native RENPY7=1 BUILD=build/host-renpy7 app" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cp -a "$sample" "$work/the_question"
cp "$here/akeno_test.rpy" "$work/the_question/game/"
# the layout of a Ren'Py 6.99.12 download: renpy/ with version_tuple, lib/ with Python 2 binaries' folders
mkdir -p "$work/the_question/renpy" "$work/the_question/lib/linux-x86_64"
printf 'import sys\nversion_tuple = (6, 99, 12, vc_version)\n' >"$work/the_question/renpy/__init__.py"
printf 'vc_version = 4372\n' >"$work/the_question/renpy/vc_version.py"
id=renpy7-test
data="$work/data"
mkdir -p "$data/library/$id"
cat >"$data/library/$id/profile.json" <<EOF
{"schema":1,"id":"$id","title":"The Question (Ren'Py 7)","engine":"renpy","runtime":"renpy","folder":"$work/the_question",
 "arguments":"test","saves":"$data/library/$id/saves","source":"import","installed":1}
EOF
SDL_AUDIODRIVER=dummy AKENO_DATA_DIR="$data" timeout 300 \
    xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play="$id" >"$work/log.txt" 2>&1 || true
grep -E "\[play\]|\[renpy7\] (Python|Ren'Py)" "$work/log.txt" | cut -c1-200 || true
grep -E "^Renderer:|^Version:|^Ren'Py " "$work/the_question/log.txt" 2>/dev/null || true
if [[ ! -f $data/library/$id/saves/akeno-test-passed.txt ]]; then
    tail -30 "$work/log.txt" >&2
    tail -30 "$work/the_question/traceback.txt" 2>/dev/null >&2 || true
    echo "Ren'Py 7 test: not passed" >&2
    exit 1
fi
grep -q "with renpy7" "$work/log.txt" || { echo "Ren'Py 7 test: Akeno did not pick Ren'Py 7" >&2; exit 1; }
echo "Ren'Py 7 test: passed (Ren'Py 6.99.12 layout -> Ren'Py 7.8.7, ending reached, saves in the profile)"
