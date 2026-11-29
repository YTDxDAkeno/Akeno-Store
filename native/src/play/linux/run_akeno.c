// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Akeno's play mode → the loader: builds a GameConfig from AkenoLinuxRun (akeno_linux.h) and runs it.
#include "akeno_linux.h"
#include "game.h"
#include "linux_audio.h"
#include "linux_openal.h"
#include "linux_sdl2.h"
#include <stdio.h>
#include <string.h>
#ifdef AKENO_LINUX_GL
#include "linux_gtk.h"
#include "linux_sdl.h"
#endif

bool akenoLinuxHasGl(void) {
#ifdef AKENO_LINUX_GL
    return true;
#else
    return false;
#endif
}

int akenoLinuxRun(const AkenoLinuxRun *request, char *failure, size_t failure_size) {
    static LinuxVirtualLibrary libraries[8];
    unsigned count = 0;
    if (request->openal) {
        libraries[count++] = linuxOpenAlLibrary;
        linuxAudioOutAttach();  // the mixer's output: platformAudio* → Akeno's SDL2 audio (hooks)
    }
    if (request->sdl2 && !request->pokemmo_adapters) libraries[count++] = akenoLinuxSdl2Library;  // PokeMMO uses SDL3
#ifdef AKENO_LINUX_GL
    if (request->pokemmo_adapters) {
        libraries[count++] = linuxSdlLibrary;
        libraries[count++] = linuxEglLibrary;
        libraries[count++] = linuxGlxLibrary;
        for (unsigned i = 0; i < 4 && count < 8; ++i) libraries[count++] = linuxGtkLibraries[i];
    }
#endif
    GameConfig config;
    memset(&config, 0, sizeof(config));
    config.root = request->root;
    config.client_path = request->program;
    config.guest_program = request->guest_program;
    config.program_name = request->program_name;
    config.working_directory = request->working_directory;
    config.library_path = request->library_path;
    for (unsigned i = 0; i < request->mounts && i < AKENO_LINUX_MOUNTS && i < GAME_MOUNTS_MAX; ++i) {
        config.mounts[i].guest = request->mount_guest[i];
        config.mounts[i].native = request->mount_native[i];
        config.mount_count = i + 1;
    }
    config.arguments = request->arguments;
    config.environment = request->environment;
    config.environment_count = request->environment_count;
    config.entry = request->entry == 1 ? GAME_ENTRY_MAIN : request->entry == 2 ? GAME_ENTRY_START : GAME_ENTRY_AUTO;
    config.virtual_libraries = count ? libraries : NULL;
    config.virtual_count = count;
    bool ok = gameRun(&config);
    int status = gameExitStatus();
    if (failure && failure_size) snprintf(failure, failure_size, "%s", ok ? "" : gameFailure());
    return ok ? 0 : status;
}
