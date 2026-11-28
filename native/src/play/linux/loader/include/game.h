// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Adapted from PokeMMO-NX (https://github.com/Petit-Prince-dev/PokeMMO-NX, include/game.h)
// Copyright (c) Petit_Prince, MIT license (LICENSES/PokeMMO-NX-MIT.txt). PS5 changes: PokeMMO-Prospero contributors.
// Changes: the platform passes the folders and arguments; no Switch applet handling.
// Akeno changes (GPL-3.0-or-later): any Linux program, not only the PokeMMO client: its guest path, argv[0], working folder,
// library search path, environment and how it is entered (exported main or e_entry); more mounts; the exit status.
#pragma once
#include "linux_dl.h"
#include <stdbool.h>

#define GAME_MOUNTS_MAX 8u
typedef enum {
    GAME_ENTRY_AUTO = 0,  // exported main when there is one (PokeMMO's GraalVM image), else e_entry
    GAME_ENTRY_MAIN = 1,  // the exported main only (upstream's tested path for PokeMMO)
    GAME_ENTRY_START = 2  // e_entry: glibc's _start → __libc_start_main (initializers, main, exit)
} GameEntry;

typedef struct {
    const char *root;         // native folder the program sees as "/" (temporary files /tmp, home LINUX_HOME)
    const char *client_path;  // native path of the executable (the loader maps the file)
    const char *guest_program;      // its path in the guest (/proc/self/exe), e.g. "/game/bin/linux/x64/PokeMMO"
    const char *program_name;       // argv[0]; NULL: the last part of guest_program
    const char *working_directory;  // guest folder it starts in; NULL: "/game"
    const char *library_path;       // guest folders for bare library names, ':'-separated; NULL: "/lib"
    struct {
        const char *guest, *native;
    } mounts[GAME_MOUNTS_MAX];      // e.g. {"/game", "<library>/game"}, {"/game/roms", "<library>/roms"}
    unsigned mount_count;
    const char *const *arguments;   // argv after the program name, NULL-terminated
    const char *const *environment; // extra "NAME=value" entries (see linuxRuntimeConfigure)
    unsigned environment_count;
    GameEntry entry;
    unsigned timeout_seconds;       // 0: wait for ever
    const LinuxVirtualLibrary *virtual_libraries;  // SDL3, EGL, GLX, OpenAL, GTK (PokeMMO); OpenAL, SDL2 (generic)
    unsigned virtual_count;
} GameConfig;

// Runs the program inside the adapters and waits for it. True when main returned 0 or exit(0) was called.
bool gameRun(const GameConfig *config);
const char *gameFailure(void);  // a short sentence, valid after gameRun returned false
int gameExitStatus(void);       // Akeno: main's result or exit's status; -1 when the program did not end normally
