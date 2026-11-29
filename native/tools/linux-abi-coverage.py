#!/usr/bin/env python3
# Akeno Gaming Hub - which imports of Linux programs Akeno's Linux runtime does not provide yet.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   python3 -I native/tools/linux-abi-coverage.py [--sdl2-table native/build/linux/host/sdl2_table.c] ELF...
#
# For each ELF (a game binary or one of its bundled libraries): DT_NEEDED, and the undefined dynamic symbols that glibc
# (libc/libm/libpthread/libdl/librt, recognised by their GLIBC_* version) or SDL2 would provide, compared with the bindings in
# src/play/linux/loader/src/linux_abi.c (+ the objects table) and the generated SDL2 table. Prints the missing ones per
# program and a summary sorted by how many programs need each symbol. Needs binutils' nm and readelf. Reads only.
import os
import re
import subprocess
import sys

here = os.path.dirname(os.path.abspath(__file__))
abi = os.path.join(here, "..", "src", "play", "linux", "loader", "src", "linux_abi.c")


def bound_names():
    names = set(re.findall(r'BIND[A-Z]*\("([A-Za-z0-9_]+)"', open(abi, encoding="utf-8").read()))
    games = os.path.join(os.path.dirname(abi), "linux_libc_games.c")
    names |= set(re.findall(r'\bB\("([A-Za-z0-9_]+)"', open(games, encoding="utf-8").read()))
    return names


def sdl2_names(table):
    if not table or not os.path.exists(table):
        return None
    return set(re.findall(r'\{"(SDL_[A-Za-z0-9_]+)"', open(table, encoding="utf-8").read()))


def needed(path):
    out = subprocess.run(["readelf", "-dW", path], capture_output=True, text=True).stdout
    return re.findall(r"\(NEEDED\)\s+Shared library: \[([^\]]+)\]", out)


def imports(path):
    out = subprocess.run(["nm", "-D", "--undefined-only", "--with-symbol-versions", path], capture_output=True, text=True).stdout
    result = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 2:
            continue
        kind, symbol = parts[-2], parts[-1]
        name, _, version = symbol.partition("@")
        version = version.lstrip("@")
        result.append((name, version, kind))
    return result


def main(argv):
    table = None
    files = []
    i = 0
    while i < len(argv):
        if argv[i] == "--sdl2-table" and i + 1 < len(argv):
            table = argv[i + 1]
            i += 2
            continue
        files.append(argv[i])
        i += 1
    if not files:
        print(__doc__ or "usage: linux-abi-coverage.py [--sdl2-table FILE] ELF...", file=sys.stderr)
        return 2
    bound = bound_names()
    sdl = sdl2_names(table)
    summary = {}
    for path in files:
        libs = needed(path)
        glibc, sdl_used, missing, missing_sdl = set(), set(), [], []
        for name, version, kind in imports(path):
            if kind == "w":
                continue  # weak: may stay NULL
            if version.startswith("GLIBC_"):
                glibc.add(name)
                if name not in bound:
                    missing.append(name)
            elif name.startswith("SDL_"):
                sdl_used.add(name)
                if sdl is not None and name not in sdl:
                    missing_sdl.append(name)
        print(f"== {path}")
        print(f"   NEEDED: {', '.join(libs)}")
        print(f"   glibc imports: {len(glibc)}, missing: {len(set(missing))}")
        for name in sorted(set(missing)):
            print(f"     - {name}")
            summary.setdefault(name, set()).add(os.path.basename(path))
        if sdl_used:
            state = "unknown (no table)" if sdl is None else f"missing: {len(set(missing_sdl))}"
            print(f"   SDL2 imports: {len(sdl_used)}, {state}")
            for name in sorted(set(missing_sdl)):
                print(f"     - {name}")
    if len(files) > 1 and summary:
        print("== missing glibc symbols by number of programs")
        for name, users in sorted(summary.items(), key=lambda item: (-len(item[1]), item[0])):
            print(f"   {len(users)}  {name}  ({', '.join(sorted(users))})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
