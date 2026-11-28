/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * Akeno Gaming Hub - the PS5 side of the Windows runtime: Wine's own Unix side
 * (ntdll.prx from Prospero Win 0.3.0) started inside Akeno's title, one program
 * per process. akeno_wine.c is adapted from Prospero Win's native/wine64_main.c
 * at tag v0.3.0 (commit 404cac6ebbb236d2486d2796fd28b9bd39f2caa6) and built by
 * native/tools/wine.sh with Prospero Win's title-side modules at that commit,
 * whose interfaces the release's PRX modules were built against.
 */
#ifndef AKENO_WINE_H
#define AKENO_WINE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct akeno_wine_config {
    const char *ntdll;        /* <runtime>/wine/lib/wine/x86_64-unix/ntdll.prx */
    const char *runtime;      /* the wine component: holds wine/ and mesa-zink/ */
    const char *prefix;       /* WINEPREFIX, made beforehand (wineboot does not run on the console) */
    const char *profile;      /* the launch in Prospero Win's profile format */
    size_t profile_length;
    const char *workdir;      /* host directory the program starts in, or NULL */
    const char *input_dir;    /* <name>.input presets for [input] preset =, or NULL */
    const char *cache;        /* MESA_SHADER_CACHE_DIR */
    /* One log line, without newline. Must not write to fds 1 and 2: those carry
     * Wine's console output to this same function. */
    void (*log)(const char *line);
    /* The program has ended (or did not close in time): leave the process the way
     * the hub wants (restart into the hub, or to the home screen). Never returns. */
    void (*leave)(const char *reason);
};

/* Runs the profile's program in Wine on a thread of its own and drives the
 * screen, the DualSense, a USB keyboard and mouse, the on-screen keyboard and
 * the audio port from this thread. Returns only when Wine could not be started:
 * a negative stage (see akeno_wine.c). Once Wine runs, the process ends through
 * config->leave. */
int akeno_wine_run(const struct akeno_wine_config *config);

#ifdef __cplusplus
}
#endif

#endif
