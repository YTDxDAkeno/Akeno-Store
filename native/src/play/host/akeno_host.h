/* Akeno Gaming Hub - the shared host layer every integrated runtime uses in play mode.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * One small C interface (usable from C and C++ runtimes) over Akeno's SDL2 port: the game
 * window (software surface or OpenGL context), presenting, the audio device, the DualSense as
 * an SDL game controller with Akeno's default mapping, the saves folder, the return to the hub
 * and the per-runtime enable/disable check. Runtimes must not open a second video, audio or pad
 * layer next to this one (AGENT_RULES "Common layer"); docs/runtimes/host-layer.md.
 *
 * Lifetime: only play mode calls akeno_host_begin(), for the one game it runs, after main()
 * decided to play; the hub never calls it, so a broken runtime cannot stop the hub starting.
 * All functions are single-threaded except the audio callback the runtime passes in.
 */
#ifndef AKENO_HOST_H
#define AKENO_HOST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AKENO_HOST_API_VERSION 1

/* ---- runtimes: compiled in (build flag) and switched on ----
 * Runtime ids as in profile.json: "easyrpg", "mkxpz", "windows", "linux", "java", ... ("gl" is
 * the GL foundation's own diagnostic). "Enabled" is guard::runtime_enabled (play/guard.hpp,
 * <data>/runtimes.json): the user's switch and the crash guard's automatic switch-off. */
int akeno_host_runtime_built(const char *runtime);   /* 1 when this build carries it */
int akeno_host_runtime_enabled(const char *runtime); /* built and guard::runtime_enabled */

/* ---- session: one game, play mode only ---- */
typedef struct AkenoHostGame
{
    const char *runtime; /* runtime id */
    const char *game_id; /* library id */
    const char *title;   /* window title / log name */
    const char *folder;  /* the game's files (absolute) */
    const char *saves;   /* the profile's saves folder (absolute, created by begin) */
} AkenoHostGame;

/* Starts the session: checks akeno_host_runtime_enabled, initialises SDL (timer, events,
 * game controller) and creates the saves folder. Returns 0, or -1 with akeno_host_error(). */
int akeno_host_begin(const AkenoHostGame *game);
/* Closes window, context, audio and pads opened through this layer. Safe to call twice. */
void akeno_host_end(void);
const char *akeno_host_error(void);       /* last error, German, never NULL */
const char *akeno_host_saves_dir(void);   /* the session's saves folder ("" outside a session) */
const char *akeno_host_data_dir(void);    /* <data> */
/* <data>/rtp/<kind> ("2000", "2003", "xp", "vx", "vxace") when it exists, else "". */
const char *akeno_host_rtp_dir(const char *kind);
void akeno_host_log(const char *format, ...)
#ifdef __GNUC__
    __attribute__((format(printf, 1, 2)))
#endif
    ;

/* ---- window ----
 * PS5: always fullscreen 1920x1080 (width/height are the game's logical size, used for
 * scaling only). Host: a resizable window of that size. GL windows need a GL build
 * (AKENO_WITH_GL); on the PS5 they use ps5-opengl's SDL video driver ("ps5gl"), which the
 * layer selects before SDL video starts; software windows use Akeno's "PS5" VideoOut driver. */
enum AkenoHostWindowKind
{
    AKENO_HOST_WINDOW_SOFTWARE = 0, /* SDL_Renderer (software) + streaming texture */
    AKENO_HOST_WINDOW_GL = 1        /* SDL_GL context, desktop core/compat profile */
};
typedef struct AkenoHostWindowSpec
{
    int kind;          /* AkenoHostWindowKind */
    int width, height; /* logical size, e.g. 640x480 */
    int gl_major, gl_minor; /* GL only, 0/0 = default 3.3 */
    int gl_core;       /* GL only: 1 core profile, 0 compatibility */
    int vsync;         /* 1 to sync presents to the display */
} AkenoHostWindowSpec;

/* Returns the SDL_Window* (as void*, so C runtimes need no SDL header), NULL with error. */
void *akeno_host_window_open(const AkenoHostWindowSpec *spec);
void *akeno_host_window(void);        /* SDL_Window* or NULL */
void *akeno_host_gl_context(void);    /* SDL_GLContext or NULL */
void *akeno_host_gl_proc(const char *name); /* SDL_GL_GetProcAddress */
void akeno_host_drawable_size(int *width, int *height);

/* Software windows: shows one XRGB8888 (0x00RRGGBB) frame, letterboxed to the screen. */
int akeno_host_present_pixels(const void *pixels, int width, int height, int pitch);
/* GL windows: SDL_GL_SwapWindow. */
void akeno_host_present_gl(void);

/* ---- audio: SDL audio device, signed 16-bit interleaved ----
 * callback NULL: queue mode (akeno_host_audio_queue). Returns the device's real rate, or -1. */
typedef void (*AkenoHostAudioCallback)(void *user, int16_t *frames, int frame_count);
int akeno_host_audio_open(int rate, int channels, AkenoHostAudioCallback callback, void *user);
int akeno_host_audio_queue(const int16_t *frames, int frame_count); /* blocks while > ~3 blocks queued */
void akeno_host_audio_pause(int paused);
void akeno_host_audio_close(void);

/* ---- input: the first DualSense as SDL game controller with Akeno's default mapping ----
 * Bits follow the PS5 layout; Akeno's default: Cross confirm, Circle back, Options menu,
 * PS / Touchpad + Options held 2 s = return to the hub (handled by akeno_host_poll). */
enum AkenoHostButton
{
    AKENO_PAD_CROSS = 1u << 0, AKENO_PAD_CIRCLE = 1u << 1, AKENO_PAD_SQUARE = 1u << 2,
    AKENO_PAD_TRIANGLE = 1u << 3, AKENO_PAD_L1 = 1u << 4, AKENO_PAD_R1 = 1u << 5,
    AKENO_PAD_L2 = 1u << 6, AKENO_PAD_R2 = 1u << 7, AKENO_PAD_L3 = 1u << 8, AKENO_PAD_R3 = 1u << 9,
    AKENO_PAD_OPTIONS = 1u << 10, AKENO_PAD_CREATE = 1u << 11, AKENO_PAD_TOUCHPAD = 1u << 12,
    AKENO_PAD_UP = 1u << 13, AKENO_PAD_DOWN = 1u << 14, AKENO_PAD_LEFT = 1u << 15,
    AKENO_PAD_RIGHT = 1u << 16, AKENO_PAD_PS = 1u << 17
};
typedef struct AkenoHostPad
{
    int connected;
    uint32_t buttons;       /* AkenoHostButton bits */
    int16_t lx, ly, rx, ry; /* SDL axis range -32768..32767 */
    uint8_t l2, r2;         /* 0..255 */
} AkenoHostPad;

/* SDL_GameController* of the first pad (opened on demand), or NULL. Runtimes that read SDL
 * controller events themselves use this; the mapping string Akeno adds is akeno_host_pad_mapping(). */
void *akeno_host_controller(void);
const char *akeno_host_pad_mapping(void);
int akeno_host_pad_read(AkenoHostPad *out); /* 1 when a pad is connected */

/* Pumps SDL events for runtimes that do not run their own loop. Returns 1 while the game should
 * go on, 0 once quit or the return-to-hub combination was seen. Runtimes with their own SDL loop
 * call akeno_host_should_return() instead after each frame. */
int akeno_host_poll(void);
int akeno_host_should_return(void);
void akeno_host_request_return(void);

/* Ends play mode the way main() would after the runtime returned: back to the hub when the hub
 * started the game, else the home screen. Never returns. exit_code < 0 records a play error. */
#ifdef __GNUC__
__attribute__((noreturn))
#endif
void akeno_host_return_to_hub(int exit_code);

#ifdef __cplusplus
}
#endif
#endif
