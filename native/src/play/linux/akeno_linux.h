// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Akeno's side of the Linux runtime's platform layer (platform_akeno.c implements loader/include/platform.h).
// What only Akeno's title has (its log, its SDL2 audio and controller, its way of ending) is passed in as hooks, so the
// C runtime does not depend on SDL or on Akeno's C++ code, and a host test runner can leave them out.
#pragma once
#include "platform.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*log)(const char *line);                          // one line, no newline (default: stderr)
    int (*audio_open)(unsigned frames);                     // 48 kHz stereo s16, see platformAudioOpen (default: none)
    int (*audio_write)(int handle, const int16_t *frames);  // blocks until queued
    void (*audio_close)(int handle);
    bool (*pad_read)(PlatformPad *pad);                     // default: no controller
    void (*quit)(void);                                     // must not return (default: exit)
    int (*open_url)(const char *url);                       // default: refused
} AkenoLinuxHooks;

// Copies the hooks (NULL members keep the defaults). Call before gameRun.
void akenoLinuxSetHooks(const AkenoLinuxHooks *hooks);

#ifdef __cplusplus
}
#endif
