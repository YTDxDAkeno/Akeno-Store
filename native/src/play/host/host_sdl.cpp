// Akeno Gaming Hub - host layer over Akeno's SDL2 port (akeno_host.h).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/host/akeno_host.h"
#include "play/host/host_core.hpp"

#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/play.hpp"

#include <SDL.h>
#include <cstdarg>
#include <cstdio>
#include <string>

using namespace akeno;

namespace
{

struct Session
{
    bool active = false;
    std::string runtime, game_id, title, saves;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    int texture_w = 0, texture_h = 0;
    SDL_GLContext context = nullptr;
    SDL_AudioDeviceID audio = 0;
    int audio_channels = 2, audio_block = 0;
    AkenoHostAudioCallback audio_callback = nullptr;
    void *audio_user = nullptr;
    SDL_GameController *pad = nullptr;
    host::ReturnCombo combo;
    bool want_return = false;
};
Session session;
std::string last_error;
std::string scratch; // rtp/data strings handed out as const char*

int fail(const std::string &message)
{
    last_error = message;
    platform::log("[host] %s", message.c_str());
    return -1;
}

void SDLCALL audio_trampoline(void *, Uint8 *stream, int bytes)
{
    const int frame_bytes = 2 * session.audio_channels;
    SDL_memset(stream, 0, bytes);
    if (session.audio_callback)
        session.audio_callback(session.audio_user, reinterpret_cast<int16_t *>(stream), bytes / frame_bytes);
}

std::uint32_t read_buttons(SDL_GameController *pad)
{
    static const struct
    {
        SDL_GameControllerButton button;
        std::uint32_t bit;
    } map[] = {{SDL_CONTROLLER_BUTTON_A, AKENO_PAD_CROSS},         {SDL_CONTROLLER_BUTTON_B, AKENO_PAD_CIRCLE},
               {SDL_CONTROLLER_BUTTON_X, AKENO_PAD_SQUARE},        {SDL_CONTROLLER_BUTTON_Y, AKENO_PAD_TRIANGLE},
               {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, AKENO_PAD_L1}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, AKENO_PAD_R1},
               {SDL_CONTROLLER_BUTTON_LEFTSTICK, AKENO_PAD_L3},    {SDL_CONTROLLER_BUTTON_RIGHTSTICK, AKENO_PAD_R3},
               {SDL_CONTROLLER_BUTTON_START, AKENO_PAD_OPTIONS},   {SDL_CONTROLLER_BUTTON_BACK, AKENO_PAD_CREATE},
               {SDL_CONTROLLER_BUTTON_TOUCHPAD, AKENO_PAD_TOUCHPAD}, {SDL_CONTROLLER_BUTTON_GUIDE, AKENO_PAD_PS},
               {SDL_CONTROLLER_BUTTON_DPAD_UP, AKENO_PAD_UP},      {SDL_CONTROLLER_BUTTON_DPAD_DOWN, AKENO_PAD_DOWN},
               {SDL_CONTROLLER_BUTTON_DPAD_LEFT, AKENO_PAD_LEFT},  {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, AKENO_PAD_RIGHT}};
    std::uint32_t bits = 0;
    for (const auto &entry : map)
        if (SDL_GameControllerGetButton(pad, entry.button))
            bits |= entry.bit;
    if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 4096)
        bits |= AKENO_PAD_L2;
    if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 4096)
        bits |= AKENO_PAD_R2;
    return bits;
}

void check_combo()
{
    if (!session.pad)
        return;
    if (session.combo.update(read_buttons(session.pad), platform::monotonic_ms()) && !session.want_return)
    {
        platform::log("[host] Touchpad + Options held: back to the hub");
        session.want_return = true;
    }
}

} // namespace

extern "C" {

int akeno_host_runtime_built(const char *runtime)
{
    if (!runtime)
        return 0;
#ifdef AKENO_WITH_GL
    if (std::string(runtime) == "gl") // the GL foundation itself (OpenGL-Test)
        return 1;
#endif
    return play::runtime_built(runtime) ? 1 : 0;
}

int akeno_host_runtime_enabled(const char *runtime)
{
    return akeno_host_runtime_built(runtime) && guard::runtime_enabled(runtime) ? 1 : 0;
}

int akeno_host_begin(const AkenoHostGame *game)
{
    if (!game || !game->runtime || !game->saves)
        return fail("Host-Schicht: unvollständige Spielangaben");
    if (session.active)
        akeno_host_end();
    if (!akeno_host_runtime_built(game->runtime))
        return fail(std::string("Die Runtime \"") + game->runtime + "\" ist in diesem Build nicht enthalten");
    if (!guard::runtime_enabled(game->runtime))
        return fail(std::string("Die Runtime \"") + game->runtime + "\" ist ausgeschaltet (Runtimes)");
    session = Session{};
    session.runtime = game->runtime;
    session.game_id = game->game_id ? game->game_id : "";
    session.title = game->title ? game->title : session.game_id;
    session.saves = game->saves;
    if (!fs::make_dirs(session.saves))
        return fail("Der Spielstandordner lässt sich nicht anlegen: " + session.saves);
    if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_EVENTS | SDL_INIT_GAMECONTROLLER) != 0)
        return fail(std::string("SDL_Init: ") + SDL_GetError());
    SDL_GameControllerAddMapping(host::pad_mapping());
    session.active = true;
    platform::log("[host] session %s (%s) saves %s", session.game_id.c_str(), session.runtime.c_str(),
                  session.saves.c_str());
    return 0;
}

void akeno_host_end(void)
{
    if (session.audio)
        SDL_CloseAudioDevice(session.audio);
    if (session.pad)
        SDL_GameControllerClose(session.pad);
    if (session.texture)
        SDL_DestroyTexture(session.texture);
    if (session.renderer)
        SDL_DestroyRenderer(session.renderer);
    if (session.context)
        SDL_GL_DeleteContext(session.context);
    if (session.window)
        SDL_DestroyWindow(session.window);
    const bool was = session.active;
    session = Session{};
    if (was)
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER);
}

const char *akeno_host_error(void) { return last_error.c_str(); }
const char *akeno_host_saves_dir(void) { return session.saves.c_str(); }

const char *akeno_host_data_dir(void)
{
    scratch = platform::data_dir();
    return scratch.c_str();
}

const char *akeno_host_rtp_dir(const char *kind)
{
    scratch.clear();
    if (kind && host::valid_rtp_kind(kind))
    {
        const std::string dir = fs::join(platform::data_dir(), std::string("rtp/") + kind);
        if (fs::is_dir(dir))
            scratch = dir;
    }
    return scratch.c_str();
}

void akeno_host_log(const char *format, ...)
{
    char line[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    platform::log("[%s] %s", session.runtime.empty() ? "host" : session.runtime.c_str(), line);
}

void *akeno_host_window_open(const AkenoHostWindowSpec *spec)
{
    if (!spec || spec->width <= 0 || spec->height <= 0)
        return fail("Host-Schicht: ungültige Fenstergröße"), nullptr;
    if (session.window)
        return fail("Host-Schicht: es gibt schon ein Spielfenster"), nullptr;
    const bool console = platform::is_console();
    const bool gl = spec->kind == AKENO_HOST_WINDOW_GL;
#ifndef AKENO_WITH_GL
    if (gl)
        return fail("Dieser Build enthält kein OpenGL (AKENO_GL=1)"), nullptr;
#endif
    // The PS5 SDL carries two video drivers: "ps5" (VideoOut, software; the hub's) and, in GL
    // builds, "ps5gl" (ps5-opengl's EGL driver). Play mode picks one before video starts.
    if (console)
        SDL_SetHint(SDL_HINT_VIDEODRIVER, gl ? host::kGlVideoDriver : "ps5");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
        return fail(std::string("SDL-Video: ") + SDL_GetError()), nullptr;
    int w = spec->width, h = spec->height;
    Uint32 flags = 0;
    if (console)
        w = host::kConsoleWidth, h = host::kConsoleHeight, flags |= SDL_WINDOW_FULLSCREEN;
    else
        flags |= SDL_WINDOW_RESIZABLE;
    if (gl)
    {
        flags |= SDL_WINDOW_OPENGL;
        if (console)
            flags &= ~SDL_WINDOW_RESIZABLE; // ps5gl: one fixed, non-resizable window
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        // --- play-mode rights: G19-safe GL request (ps5-opengl's "ps5gl"/SDL_ps5g19.c accepts only one
        // unshared context with default flags, 3.3-4.6 Core or Compatibility up to 4.6, double-buffered RGBA8
        // without MSAA/stereo/accumulation/sRGB). Request exactly that, so SDL_GL_CreateContext is not rejected
        // (console test 01.006.005: the ps5gl path failed with the G19 message, EGL direct passed). ---
        int major = spec->gl_major > 0 ? spec->gl_major : 3;
        int minor = spec->gl_major > 0 ? spec->gl_minor : 3;
        const bool core = spec->gl_core != 0;
        if (major < 3 || (major == 3 && minor < 3))
            major = 3, minor = 3; // the driver's lowest accepted version
        if (major > 4 || (major == 4 && minor > 6))
            major = 4, minor = 6; // and its highest
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                            core ? SDL_GL_CONTEXT_PROFILE_CORE : SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
        // The attributes the G19 driver checks explicitly: no context flags (debug/forward/robust), no shared
        // context, no no-error, reset-on-flush, no notification, no sRGB, no multisampling.
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_NO_ERROR, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_RELEASE_BEHAVIOR, SDL_GL_CONTEXT_RELEASE_BEHAVIOR_FLUSH);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_RESET_NOTIFICATION, SDL_GL_CONTEXT_RESET_NO_NOTIFICATION);
        SDL_GL_SetAttribute(SDL_GL_FRAMEBUFFER_SRGB_CAPABLE, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        SDL_GL_SetAttribute(SDL_GL_STEREO, 0);
        platform::log("[host] GL request: %d.%d %s, flags 0, unshared (ps5gl/G19 contract)", major, minor,
                      core ? "Core" : "Compatibility");
        // --- end play-mode rights ---
    }
    session.window = SDL_CreateWindow(session.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h, flags);
    if (!session.window)
        return fail(std::string("SDL_CreateWindow: ") + SDL_GetError()), nullptr;
    if (gl)
    {
        session.context = SDL_GL_CreateContext(session.window);
        if (!session.context)
        {
            fail(std::string("SDL_GL_CreateContext: ") + SDL_GetError());
            // --- play-mode rights: which attributes the driver actually saw, for the console log ---
            int gl_major = 0, gl_minor = 0, gl_profile = 0, gl_flags = -1;
            SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, &gl_major);
            SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &gl_minor);
            SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &gl_profile);
            SDL_GL_GetAttribute(SDL_GL_CONTEXT_FLAGS, &gl_flags);
            platform::log("[host] GL context refused: version %d.%d profile 0x%x flags 0x%x", gl_major, gl_minor,
                          gl_profile, gl_flags);
            // --- end play-mode rights ---
            SDL_DestroyWindow(session.window);
            session.window = nullptr;
            return nullptr;
        }
        SDL_GL_MakeCurrent(session.window, session.context);
        SDL_GL_SetSwapInterval(spec->vsync ? 1 : 0);
    }
    else
    {
        if (console)
            SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software"); // the PS5 SDL has only the software renderer
        session.renderer = SDL_CreateRenderer(session.window, -1, spec->vsync ? SDL_RENDERER_PRESENTVSYNC : 0);
        if (!session.renderer)
            return fail(std::string("SDL_CreateRenderer: ") + SDL_GetError()), nullptr;
    }
    platform::log("[host] %s window %dx%d (game %dx%d)", gl ? "GL" : "software", w, h, spec->width, spec->height);
    return session.window;
}

void *akeno_host_window(void) { return session.window; }
void *akeno_host_gl_context(void) { return session.context; }
void *akeno_host_gl_proc(const char *name) { return session.context ? SDL_GL_GetProcAddress(name) : nullptr; }

void akeno_host_drawable_size(int *width, int *height)
{
    int w = 0, h = 0;
    if (session.window)
    {
        if (session.context)
            SDL_GL_GetDrawableSize(session.window, &w, &h);
        else
            SDL_GetWindowSize(session.window, &w, &h);
    }
    if (width)
        *width = w;
    if (height)
        *height = h;
}

int akeno_host_present_pixels(const void *pixels, int width, int height, int pitch)
{
    if (!session.renderer || !pixels)
        return -1;
    if (!session.texture || session.texture_w != width || session.texture_h != height)
    {
        if (session.texture)
            SDL_DestroyTexture(session.texture);
        session.texture = SDL_CreateTexture(session.renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, width, height);
        if (!session.texture)
            return fail(std::string("SDL_CreateTexture: ") + SDL_GetError());
        session.texture_w = width, session.texture_h = height;
    }
    SDL_UpdateTexture(session.texture, nullptr, pixels, pitch);
    int sw = 0, sh = 0;
    SDL_GetRendererOutputSize(session.renderer, &sw, &sh);
    const host::Rect r = host::letterbox(width, height, sw, sh);
    const SDL_Rect dst{r.x, r.y, r.w, r.h};
    SDL_SetRenderDrawColor(session.renderer, 0, 0, 0, 255);
    SDL_RenderClear(session.renderer);
    SDL_RenderCopy(session.renderer, session.texture, nullptr, &dst);
    SDL_RenderPresent(session.renderer);
    check_combo();
    return 0;
}

void akeno_host_present_gl(void)
{
    if (session.window && session.context)
        SDL_GL_SwapWindow(session.window);
    check_combo();
}

int akeno_host_audio_open(int rate, int channels, AkenoHostAudioCallback callback, void *user)
{
    if (session.audio)
        akeno_host_audio_close();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return fail(std::string("SDL-Audio: ") + SDL_GetError());
    SDL_AudioSpec want{}, have{};
    want.freq = rate > 0 ? rate : 48000;
    want.format = AUDIO_S16SYS;
    want.channels = static_cast<Uint8>(channels > 0 ? channels : 2);
    want.samples = 1024;
    session.audio_callback = callback;
    session.audio_user = user;
    want.callback = callback ? audio_trampoline : nullptr;
    session.audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!session.audio)
        return fail(std::string("SDL_OpenAudioDevice: ") + SDL_GetError());
    session.audio_channels = have.channels;
    session.audio_block = have.samples;
    SDL_PauseAudioDevice(session.audio, 0);
    return have.freq;
}

int akeno_host_audio_queue(const int16_t *frames, int frame_count)
{
    if (!session.audio || session.audio_callback || frame_count < 0)
        return -1;
    const Uint32 bytes = static_cast<Uint32>(frame_count) * 2u * static_cast<Uint32>(session.audio_channels);
    const Uint32 limit = static_cast<Uint32>(session.audio_block) * 2u * session.audio_channels * 3u;
    while (SDL_GetQueuedAudioSize(session.audio) > limit)
        SDL_Delay(2);
    return SDL_QueueAudio(session.audio, frames, bytes) == 0 ? 0 : -1;
}

void akeno_host_audio_pause(int paused)
{
    if (session.audio)
        SDL_PauseAudioDevice(session.audio, paused ? 1 : 0);
}

void akeno_host_audio_close(void)
{
    if (session.audio)
        SDL_CloseAudioDevice(session.audio);
    session.audio = 0;
    session.audio_callback = nullptr;
}

void *akeno_host_controller(void)
{
    if (session.pad && !SDL_GameControllerGetAttached(session.pad))
    {
        SDL_GameControllerClose(session.pad);
        session.pad = nullptr;
    }
    for (int i = 0; !session.pad && i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i))
            session.pad = SDL_GameControllerOpen(i);
    return session.pad;
}

const char *akeno_host_pad_mapping(void) { return host::pad_mapping(); }

int akeno_host_pad_read(AkenoHostPad *out)
{
    if (!out)
        return 0;
    *out = AkenoHostPad{};
    SDL_GameController *pad = static_cast<SDL_GameController *>(akeno_host_controller());
    if (!pad)
        return 0;
    SDL_GameControllerUpdate();
    out->connected = 1;
    out->buttons = read_buttons(pad);
    out->lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
    out->ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
    out->rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
    out->ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
    out->l2 = static_cast<uint8_t>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) >> 7);
    out->r2 = static_cast<uint8_t>(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) >> 7);
    return 1;
}

int akeno_host_poll(void)
{
    SDL_Event event;
    while (SDL_PollEvent(&event))
        if (event.type == SDL_QUIT)
            session.want_return = true;
    akeno_host_controller();
    check_combo();
    return session.want_return ? 0 : 1;
}

int akeno_host_should_return(void)
{
    if (!session.pad)
        akeno_host_controller();
    check_combo();
    return session.want_return ? 1 : 0;
}

void akeno_host_request_return(void) { session.want_return = true; }

void akeno_host_return_to_hub(int exit_code)
{
    const std::string game = session.game_id;
    akeno_host_end();
    guard::mark_clean_exit(); // the runtime ends the process itself (play::run does not return)
    if (exit_code < 0)
    {
        fs::make_dirs(fs::join(platform::data_dir(), "launch"));
        fs::write_atomic(fs::join(platform::data_dir(), "launch/play-error.txt"),
                         game + "\n" + (last_error.empty() ? "Das Spiel wurde mit einem Fehler beendet" : last_error) + "\n");
    }
    if (play::current_request().from_hub || exit_code < 0)
        platform::restart({"--return=" + game});
    platform::quit();
}

} // extern "C"
