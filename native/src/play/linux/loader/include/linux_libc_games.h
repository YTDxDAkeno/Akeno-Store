// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Akeno (new file): glibc functions ordinary Linux games need beyond PokeMMO's client (linux_libc_games.c).
#pragma once
#include <stdint.h>

uintptr_t linuxGamesLookup(const char *name); // function address, 0 when not one of these
uintptr_t linuxGamesObject(const char *name); // data object (in6addr_any ...), 0 when unknown
unsigned linuxGamesCount(void);               // for the coverage report
const char *linuxGamesName(unsigned index);
