#!/usr/bin/env bash
# Akeno Gaming Hub - plays real JARs through Akeno's Java runtime on the Linux host.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   bash tests/java/run.sh <akeno built with JAVA=1>     (make java-test does both)
#
# Builds a test game (main JAR + lib/dep.jar via Class-Path) with the host javac, writes start
# profiles into a temporary Akeno data folder and runs "akeno --play=<id>" for: a normal run
# (output routing, saves in user.home, non-daemon thread), System.exit(7) and an exception.
set -euo pipefail

akeno=${1:?usage: run.sh <akeno binary>}
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export AKENO_DATA_DIR="$work/data"
# The game runs on the JVM Akeno loads, not on this shell's JDK settings.
unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS JDK_JAVA_OPTIONS
# A start that fails restarts into the hub (as on the console); headless, and ended by timeout.
export SDL_VIDEODRIVER=dummy
play() { timeout "${2:-60}" "$akeno" --play="$1" || true; }
game="$work/data/library/javatest/game"
mkdir -p "$game/lib" "$work/classes"

javac --release 17 -d "$work/classes" "$here/src/akenodep/Dep.java" "$here/src/akenotest/Hello.java"
jar --create --file "$game/lib/dep.jar" -C "$work/classes" akenodep
printf 'Main-Class: akenotest.Hello\nClass-Path: lib/dep.jar\n' >"$work/manifest.txt"
jar --create --file "$game/Hello.jar" --manifest "$work/manifest.txt" -C "$work/classes" akenotest

profile() { # id arguments
    mkdir -p "$work/data/library/$1"
    cat >"$work/data/library/$1/profile.json" <<EOF
{"schema": 1, "id": "$1", "title": "Java-Test $1", "engine": "java", "runtime": "java",
 "folder": "$game", "saves": "$work/data/library/$1/saves", "program": "Hello.jar", "arguments": "$2",
 "source": "import"}
EOF
}
failures=0
expect() { # file pattern what
    if grep -q -- "$2" "$1"; then echo "  ok: $3"; else echo "  FAIL: $3 (no \"$2\" in $1)"; failures=$((failures + 1)); fi
}

echo "== normal run"
profile javatest 'normal \"two words\"'
play javatest >"$work/normal.out" 2>&1
log="$work/data/library/javatest/saves/java.log"
expect "$log" "hello from" "System.out reaches java.log"
expect "$log" "args=normal|two words" "arguments are passed"
expect "$log" "stderr line" "System.err reaches java.log"
expect "$log" "dependency: dep-ok" "Class-Path of the manifest"
expect "$log" "worker done" "VM waits for non-daemon threads"
expect "$log" "main returns" "main returns"
expect "$work/normal.out" "\[java\] hello from" "game output in Akeno's log"
expect "$work/normal.out" "Java ended with 0" "exit code 0"
expect "$work/data/library/javatest/saves/save.txt" "saved" "user.home is the saves folder"
expect "$log" "cwd=$game" "working directory is the JAR's folder"

echo "== System.exit(7)"
profile javaexit 'exit'
play javaexit >"$work/exit.out" 2>&1
expect "$work/exit.out" "System.exit(7)" "System.exit reaches the exit hook"
expect "$work/exit.out" "the VM ends the process with 7" "exit code reported"
expect "$work/data/library/javaexit/saves/java.log" "worker done" "output flushed before exit"

echo "== exception in main"
profile javathrow 'throw'
play javathrow >"$work/throw.out" 2>&1
expect "$work/data/library/javathrow/saves/java.log" "IllegalStateException: boom" "exception printed"
expect "$work/throw.out" "Java ended with 1" "exit code 1 as the java launcher"

echo "== missing JAR"
profile javamissing ''
sed -i 's/"Hello.jar"/"Missing.jar"/' "$work/data/library/javamissing/profile.json"
play javamissing 8 >"$work/missing.out" 2>&1
expect "$work/missing.out" "\[play\] Die JAR-Datei fehlt: Missing.jar" "clear error, back to the hub"

if ((failures)); then
    echo "java-test: $failures failures"
    for f in "$work"/*.out; do echo "--- $f"; tail -20 "$f"; done
    exit 1
fi
echo "java-test: all passed"
