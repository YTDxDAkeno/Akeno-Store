// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Akeno Gaming Hub contributors
//
// Host test runner for Akeno's Linux runtime: runs one Linux x86-64 program inside the loader (the same code the PS5 title
// links), with Akeno's platform layer, and exits with the program's status. Not shipped.
//
//   akeno-linux-run --root DIR --game DIR --program PATH [--entry auto|main|start] [--lib a:b] [--env NAME=value]...
//                   [--mount GUEST=NATIVE]... [--timeout SECONDS] [--openal] [--sdl2] [-- arguments]
//
// The game folder is the guest's /game; PATH is the program's path inside it (e.g. "bin/game"). Log lines go to stderr.
#include "akeno_linux.h"
#include "game.h"
#include "linux_openal.h"
#include "linux_sdl2.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int main(int argc, char **argv) {
    const char *root = NULL, *game = NULL, *program = NULL, *library_path = "/game/lib:/game", *arguments[24] = {0};
    const char *environment[16];
    unsigned environment_count = 0, argument_count = 0, timeout = 60;
    GameConfig config = {0};
    static char natives[GAME_MOUNTS_MAX][1024], guests[GAME_MOUNTS_MAX][256];
    bool openal = false, sdl2 = false;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        const char *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(arg, "--root") && next) root = argv[++i];
        else if (!strcmp(arg, "--game") && next) game = argv[++i];
        else if (!strcmp(arg, "--program") && next) program = argv[++i];
        else if (!strcmp(arg, "--lib") && next) library_path = argv[++i];
        else if (!strcmp(arg, "--timeout") && next) timeout = (unsigned)atoi(argv[++i]);
        else if (!strcmp(arg, "--openal")) openal = true;
        else if (!strcmp(arg, "--sdl2")) sdl2 = true;  // the virtual libSDL2-2.0.so.0 bound to this machine's SDL2
        else if (!strcmp(arg, "--entry") && next) {
            ++i;
            config.entry = !strcmp(next, "main") ? GAME_ENTRY_MAIN : !strcmp(next, "start") ? GAME_ENTRY_START : GAME_ENTRY_AUTO;
        } else if (!strcmp(arg, "--env") && next && environment_count < 16) environment[environment_count++] = argv[++i];
        else if (!strcmp(arg, "--mount") && next && strchr(next, '=') && config.mount_count + 1 < GAME_MOUNTS_MAX) {
            ++i;
            unsigned m = 1 + config.mount_count;  // slot 0 is /game
            snprintf(guests[m], sizeof(guests[m]), "%.*s", (int)(strchr(next, '=') - next), next);
            snprintf(natives[m], sizeof(natives[m]), "%s", strchr(next, '=') + 1);
            ++config.mount_count;
        } else if (!strcmp(arg, "--")) {
            for (++i; i < argc && argument_count < 23; ++i) arguments[argument_count++] = argv[i];
        } else {
            fprintf(stderr, "usage: %s --root DIR --game DIR --program PATH [--entry auto|main|start] [--lib a:b] [--env N=V] "
                            "[--mount G=N] [--timeout S] [--openal] [--sdl2] [-- args]\n", argv[0]);
            return 2;
        }
    }
    if (!root || !game || !program) {
        fprintf(stderr, "--root, --game and --program are required\n");
        return 2;
    }
    mkdir(root, 0700);
    static char native_program[1200], guest_program[300];
    snprintf(native_program, sizeof(native_program), "%s/%s", game, program);
    snprintf(guest_program, sizeof(guest_program), "/game/%s", program);
    snprintf(guests[0], sizeof(guests[0]), "/game");
    snprintf(natives[0], sizeof(natives[0]), "%s", game);
    ++config.mount_count;
    for (unsigned i = 0; i < config.mount_count; ++i) {
        config.mounts[i].guest = guests[i];
        config.mounts[i].native = natives[i];
    }
    static const LinuxVirtualLibrary *none;
    (void)none;
    static LinuxVirtualLibrary libraries[2];
    unsigned virtual_count = 0;
    if (openal) libraries[virtual_count++] = linuxOpenAlLibrary;
    if (sdl2) libraries[virtual_count++] = akenoLinuxSdl2Library;
    config.root = root;
    config.client_path = native_program;
    config.guest_program = guest_program;
    config.library_path = library_path;
    config.arguments = arguments;
    config.environment = environment;
    config.environment_count = environment_count;
    config.timeout_seconds = timeout;
    config.virtual_libraries = virtual_count ? libraries : NULL;
    config.virtual_count = virtual_count;
    akenoLinuxSetHooks(NULL);
    bool ok = gameRun(&config);
    int status = gameExitStatus();
    fprintf(stderr, "akeno-linux-run: %s, exit status %d%s%s\n", ok ? "ok" : "failed", status, ok ? "" : ": ", ok ? "" : gameFailure());
    fflush(stdout);
    _Exit(status >= 0 ? status : 125);  // the program's threads may still run: leave without running anything else
}
