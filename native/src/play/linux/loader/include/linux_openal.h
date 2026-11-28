// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// The virtual "libopenal" (linux_al.c, served by the software mixer of linux_audio.c). Upstream declared it in linux_sdl.h
// next to the SDL3/EGL libraries; Akeno keeps it here so the generic runtime needs no part of the GL adapters.
#pragma once
#include "linux_dl.h"

extern const LinuxVirtualLibrary linuxOpenAlLibrary;
