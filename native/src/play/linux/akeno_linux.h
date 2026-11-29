// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Akeno's side of the Linux runtime's platform layer (platform_akeno.c implements loader/include/platform.h).
// What only Akeno's title has (its log, its SDL2 audio and controller, its way of ending) is passed in as hooks, so the
// C runtime does not depend on SDL or on Akeno's C++ code, and a host test runner can leave them out.
#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#include "platform.h"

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

// One run of a Linux program, in plain C types for Akeno's C++ play mode (run_akeno.c builds the loader's GameConfig).
#define AKENO_LINUX_MOUNTS 8
typedef struct {
    const char *root;              // native folder the program sees as "/"
    const char *program;           // native path of the ELF
    const char *guest_program;     // its guest path, e.g. "/game/bin/spiel"
    const char *program_name;      // argv[0], NULL: last part of guest_program
    const char *working_directory; // guest folder, NULL: "/game"
    const char *library_path;      // guest folders for libraries, ':'-separated
    const char *mount_guest[AKENO_LINUX_MOUNTS], *mount_native[AKENO_LINUX_MOUNTS];
    unsigned mounts;
    const char *const *arguments;  // NULL-terminated, after argv[0]
    const char *const *environment;
    unsigned environment_count;
    int entry;                     // 0 auto, 1 exported main, 2 e_entry (GameEntry)
    bool openal;                   // the virtual libopenal (and the audio output through the hooks)
    bool sdl2;                     // the virtual libSDL2-2.0.so.0: the game's SDL2 calls go to Akeno's SDL2 (linux_sdl2.c)
    bool pokemmo_adapters;         // PokeMMO's SDL3/EGL/GLX/GTK (only in builds with AKENO_LINUX_GL)
} AkenoLinuxRun;
// Runs it and waits. The program's exit status (>= 0), or -1 when it could not start or ended abnormally (abort, a fault
// trap, an import without adapter); `failure` then holds an English sentence for the log.
int akenoLinuxRun(const AkenoLinuxRun *run, char *failure, size_t failure_size);
bool akenoLinuxHasGl(void);  // the PokeMMO GL adapters are linked

#ifdef __cplusplus
}
#endif
