/* Akeno Gaming Hub - ps5-opengl's SDL2 video driver as a SECOND driver ("ps5gl") in Akeno's SDL.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * ps5-opengl v1.0.2 (darkxex, GPL-3.0-or-later) ships integration/SDL2/SDL_ps5g19.c, which
 * replaces SDL's "ps5" VideoOut driver. Akeno's hub keeps "ps5" (software renderer); only play
 * mode for a GL runtime asks for "ps5gl" via SDL_HINT_VIDEODRIVER (native/src/play/host). The
 * upstream file is included unchanged (copied by ps5/tools/build-sdl.sh from the pinned source);
 * its bootstrap symbol is renamed so both drivers link, and the device is only created when
 * "ps5gl" was asked for by name, so a failing "ps5" driver can never fall through to EGL in the hub.
 */
#define PS5_bootstrap AKENO_PS5GL_upstream_bootstrap
#include "SDL_ps5g19.c"
#undef PS5_bootstrap
#include "SDL_hints.h"

static SDL_VideoDevice *akeno_ps5gl_create(void)
{
    const char *hint = SDL_GetHint(SDL_HINT_VIDEODRIVER);
    if (!hint || SDL_strcasecmp(hint, "ps5gl") != 0) {
        SDL_SetError("ps5gl is only used when SDL_VIDEODRIVER=ps5gl");
        return NULL;
    }
    return create_device();
}

VideoBootStrap PS5GL_bootstrap = { "ps5gl", "PS5 OpenGL (ps5-opengl EGL)", akeno_ps5gl_create, NULL };
