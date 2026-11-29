#!/usr/bin/env bash
# Akeno Gaming Hub - runs real Linux programs through Akeno's Linux runtime on the host (make linux-test).
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   1. guest.c (C, glibc): stdio, files, folders, pthreads, constructor, atexit, environment, a DT_NEEDED library, dlopen;
#      must print "ALL CHECKS PASSED" and end with exit status 7.
#   2. a C++ program (iostream, std::thread, exceptions) with the host's libstdc++.so.6 and libgcc_s.so.1 copied into its
#      lib/ folder, as a game that bundles its C++ runtime would ship them; skipped when g++ or those files are missing.
#   3. games.c: the glibc functions SuperTux, OpenTTD, Neverball, SuperTuxKart and Godot import (linux_libc_games.c).
#   4. sdl2.c (an SDL2 game in miniature, DT_NEEDED libSDL2-2.0.so.0) through the virtual SDL2 bridged to this machine's SDL2
#      (offscreen video, dummy audio): renderer pixels, events, timers, threads, audio callback, base/pref folders, RWops.
set -euo pipefail

native=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
runner="$native/build/linux/host/akeno-linux-run"
work="$native/build/linux/test"
cc=${GUEST_CC:-gcc}
cxx=${GUEST_CXX:-g++}
[[ -x $runner ]] || { echo "missing $runner: run tools/linux-runtime.sh host" >&2; exit 2; }
rm -rf "$work"
mkdir -p "$work/c/game/lib" "$work/c/game/data" "$work/cxx/game/lib"

echo "  guest.c"
echo hallo >"$work/c/game/data/hallo.txt"
"$cc" -O2 -fPIC -shared -o "$work/c/game/lib/libakeno-plugin.so" "$native/tests/linux/plugin.c"
"$cc" -O2 -fPIC -shared -DDYNAMIC -o "$work/c/game/lib/libakeno-dynamic.so" "$native/tests/linux/plugin.c"
"$cc" -O2 -pthread -o "$work/c/game/guest" "$native/tests/linux/guest.c" -L"$work/c/game/lib" -lakeno-plugin -Wl,-rpath,'$ORIGIN/lib'
status=0
"$runner" --root "$work/c/root" --game "$work/c/game" --program guest --env AKENO_TEST=ja --timeout 30 -- eins zwei \
    2>"$work/c/log" || status=$?
grep -o 'client.out .*' "$work/c/log" | sed 's/^client.out /    /'
if [[ $status -ne 7 ]] || ! grep -q "client.out ALL CHECKS PASSED" "$work/c/log"; then
    echo "  guest.c FAILED (exit status $status, log: $work/c/log)" >&2
    exit 1
fi
if grep -q "game.trap.called" "$work/c/log"; then
    echo "  guest.c reached imports without an adapter:" >&2
    grep "game.trap.called" "$work/c/log" >&2
    exit 1
fi
echo "  guest.c passed (exit status 7 came through)"

echo "  games.c (glibc functions of ordinary games)"
mkdir -p "$work/games/game"
"$cc" -O2 -o "$work/games/game/games" "$native/tests/linux/games.c" -lm
status=0
"$runner" --root "$work/games/root" --game "$work/games/game" --program games --timeout 30 2>"$work/games/log" || status=$?
grep -o "client.out .*" "$work/games/log" | sed "s/^client.out /    /"
if [[ $status -ne 0 ]] || ! grep -q "client.out GAMES CHECKS PASSED" "$work/games/log" || grep -q "game.trap.called" "$work/games/log"; then
    echo "  games.c FAILED (exit status $status, log: $work/games/log)" >&2
    grep "game.trap.called" "$work/games/log" >&2 || true
    exit 1
fi
echo "  games.c passed"

echo "  sdl2.c through the virtual libSDL2-2.0.so.0"
mkdir -p "$work/sdl2/game/data" "$work/sdl2/home"
echo hallo >"$work/sdl2/game/data/hallo.txt"
"$cc" -O2 -o "$work/sdl2/game/sdl2test" "$native/tests/linux/sdl2.c" $(pkg-config --cflags --libs sdl2)
status=0
SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy "$runner" --root "$work/sdl2/root" --game "$work/sdl2/game" --program sdl2test \
    --sdl2 --env AKENO_TEST=ja --env HOME=/home/akeno --mount /home/akeno="$work/sdl2/home" --timeout 30 2>"$work/sdl2/log" || status=$?
grep -o "client.out .*" "$work/sdl2/log" | sed "s/^client.out /    /"
if [[ $status -ne 0 ]] || ! grep -q "client.out SDL2 CHECKS PASSED" "$work/sdl2/log" || grep -q "game.trap.called" "$work/sdl2/log"; then
    echo "  sdl2.c FAILED (exit status $status, log: $work/sdl2/log)" >&2
    exit 1
fi
echo "  sdl2.c passed"

stdcxx=$("$cxx" -print-file-name=libstdc++.so.6 2>/dev/null || true)
gcc_s=$("$cc" -print-file-name=libgcc_s.so.1 2>/dev/null || true)
if ! command -v "$cxx" >/dev/null || [[ ! -f $stdcxx || ! -f $gcc_s ]]; then
    echo "  C++ test skipped (no $cxx, libstdc++.so.6 or libgcc_s.so.1)"
    exit 0
fi
echo "  C++ program with a bundled libstdc++"
cat >"$work/cxx/main.cpp" <<'EOF'
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
struct Global { Global() { std::cout << "global constructor" << std::endl; } } global;
int main() {
    std::vector<std::string> parts{"Ak", "eno"};
    std::map<std::string, int> values;
    std::string joined;
    for (const auto &part : parts) joined += part;
    std::thread worker([&] { values["thread"] = 2; });
    worker.join();
    try {
        throw std::runtime_error("expected");
    } catch (const std::exception &error) {
        std::cout << "caught " << error.what() << std::endl;
    }
    std::cout << joined << " " << values["thread"] << " CXX OK" << std::endl;
    return 0;
}
EOF
"$cxx" -O2 -pthread -o "$work/cxx/game/cxx" "$work/cxx/main.cpp"
cp -L "$stdcxx" "$gcc_s" "$work/cxx/game/lib/"
status=0
"$runner" --root "$work/cxx/root" --game "$work/cxx/game" --program cxx --timeout 30 2>"$work/cxx/log" || status=$?
grep -o 'client.out .*' "$work/cxx/log" | sed 's/^client.out /    /'
if [[ $status -ne 0 ]] || ! grep -q "client.out Akeno 2 CXX OK" "$work/cxx/log" || ! grep -q "client.out caught expected" "$work/cxx/log"; then
    echo "  C++ test FAILED (exit status $status, log: $work/cxx/log)" >&2
    exit 1
fi
echo "  C++ test passed"
