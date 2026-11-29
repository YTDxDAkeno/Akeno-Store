// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// The virtual libSDL2-2.0.so.0: a Linux game's SDL2 calls bound to the SDL2 Akeno is linked with (see linux_sdl2.c).
#pragma once
#include "linux_dl.h"
#include <stdint.h>

extern const LinuxVirtualLibrary akenoLinuxSdl2Library;
uintptr_t akenoLinuxSdl2Lookup(const char *name); // 0 when SDL2 has no such function
