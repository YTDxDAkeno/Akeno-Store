#!/usr/bin/env bash
# Akeno Gaming Hub - host test of the Ren'Py runtime (Ren'Py 8.5, CPython 3.12.12) through Akeno's play mode.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   native/tests/renpy/run.sh [akeno binary]   (build: native/tools/renpy.sh host, make -C native app RENPY=1)
#
# Plays "The Question", the sample game in Ren'Py's own pinned source tree (MIT, part of the
# Ren'Py repository), with `akeno --play=<id>` under Xvfb. The profile's arguments run Ren'Py's
# own test runner with the game's testcase "bad_end" (testcases.rpy: Start, advance to the choice,
# pick "ask her later", advance to the ending, back to the main menu): simulated clicks, not a
# person. The test passes when Ren'Py reports "Status: PASSED" and wrote its data into the
# profile's saves folder (--savedir).
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
native=$(cd "$here/../.." && pwd)
akeno=${1:-$native/build/host/akeno}
testcase=${RENPY_TESTCASE:-bad_end}
sample="$native/build/renpy/src/renpy/the_question"
[[ -d $sample/game ]] || { echo "the_question missing: native/tools/renpy.sh fetch" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

cp -a "$sample" "$work/the_question"
id=renpy-test
data="$work/data"
mkdir -p "$data/library/$id"
cat >"$data/library/$id/profile.json" <<EOF
{"schema":1,"id":"$id","title":"The Question","engine":"renpy","runtime":"renpy","folder":"$work/the_question",
 "arguments":"test $testcase","saves":"$data/library/$id/saves","source":"import","installed":1}
EOF
SDL_AUDIODRIVER=dummy AKENO_DATA_DIR="$data" timeout 300 \
    xvfb-run -a -s "-screen 0 1280x720x24" "$akeno" --play="$id" >"$work/log.txt" 2>&1 || true
grep -E "\[play\]|\[rpytest\] (Ren'Py|Python|Status)|Test cases" "$work/log.txt" || true
grep -E "^Renderer:|^Version:" "$work/the_question/log.txt" 2>/dev/null || true
if ! grep -q "Status: PASSED" "$work/log.txt"; then
    tail -30 "$work/log.txt" >&2
    cat "$data/launch/play-error.txt" 2>/dev/null >&2 || true
    echo "Ren'Py test: $testcase not passed" >&2
    exit 1
fi
[[ -f $data/library/$id/saves/persistent ]] || { echo "Ren'Py test: no data in the saves folder" >&2; exit 1; }
echo "Ren'Py test: The Question, testcase $testcase bestanden; Spielstände in $data/library/$id/saves"
