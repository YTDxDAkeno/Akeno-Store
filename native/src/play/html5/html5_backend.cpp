// Akeno Gaming Hub - the HTML5 runtime's play side: a web game page (web_page.hpp) in a full-screen
// SDL window with SDL audio and the DualSense, no browser interface.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Play mode is a fresh process: this owns SDL video, audio and the controller (Akeno's SDL2 port
// on the PS5; the hub's window does not exist here). The page's display canvas is composed over
// its CSS background and scaled to the screen with the aspect kept.
//
// Controls: the Gamepad API sees the DualSense in the standard mapping. Games that only read the
// keyboard get keys from the controller until they call navigator.getGamepads(): d-pad and left
// stick = arrow keys, Cross = Enter, Circle = Escape, Square = Space, Triangle = Shift,
// L1/R1 = PageUp/PageDown, Options = Escape. Create + Options together (or F10 / closing the
// window on the PC) ends the game and returns to the hub.
//
// Host test hooks: AKENO_HTML5_FRAMES=<n> stops after n frames, AKENO_HTML5_SHOT=<file.png> then
// writes the composed screen, AKENO_HTML5_KEYS="<frame>:<code>[+|-],..." presses/releases keys.
#ifdef AKENO_WITH_HTML5
#include "core/fs.hpp"
#include "core/image.hpp"
#include "platform/platform.hpp"
#include "play/html5/audio_mixer.hpp"
#include "play/html5/web_page.hpp"
#include "play/library.hpp"
#include "play/play.hpp"
#include "runtime/html5.hpp"

#include <SDL.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>

namespace akeno::play
{

namespace
{

using namespace akeno::html5;

const char *dom_code(SDL_Scancode sc)
{
    static char buf[16];
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z)
    {
        std::snprintf(buf, sizeof buf, "Key%c", 'A' + (sc - SDL_SCANCODE_A));
        return buf;
    }
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9)
    {
        std::snprintf(buf, sizeof buf, "Digit%c", '1' + (sc - SDL_SCANCODE_1));
        return buf;
    }
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12)
    {
        std::snprintf(buf, sizeof buf, "F%d", 1 + (sc - SDL_SCANCODE_F1));
        return buf;
    }
    switch (sc)
    {
    case SDL_SCANCODE_0: return "Digit0";
    case SDL_SCANCODE_LEFT: return "ArrowLeft";
    case SDL_SCANCODE_RIGHT: return "ArrowRight";
    case SDL_SCANCODE_UP: return "ArrowUp";
    case SDL_SCANCODE_DOWN: return "ArrowDown";
    case SDL_SCANCODE_RETURN: return "Enter";
    case SDL_SCANCODE_KP_ENTER: return "NumpadEnter";
    case SDL_SCANCODE_ESCAPE: return "Escape";
    case SDL_SCANCODE_SPACE: return "Space";
    case SDL_SCANCODE_TAB: return "Tab";
    case SDL_SCANCODE_BACKSPACE: return "Backspace";
    case SDL_SCANCODE_LSHIFT: return "ShiftLeft";
    case SDL_SCANCODE_RSHIFT: return "ShiftRight";
    case SDL_SCANCODE_LCTRL: return "ControlLeft";
    case SDL_SCANCODE_RCTRL: return "ControlRight";
    case SDL_SCANCODE_LALT: return "AltLeft";
    case SDL_SCANCODE_RALT: return "AltRight";
    case SDL_SCANCODE_PAGEUP: return "PageUp";
    case SDL_SCANCODE_PAGEDOWN: return "PageDown";
    case SDL_SCANCODE_HOME: return "Home";
    case SDL_SCANCODE_END: return "End";
    case SDL_SCANCODE_INSERT: return "Insert";
    case SDL_SCANCODE_DELETE: return "Delete";
    case SDL_SCANCODE_MINUS: return "Minus";
    case SDL_SCANCODE_EQUALS: return "Equal";
    case SDL_SCANCODE_COMMA: return "Comma";
    case SDL_SCANCODE_PERIOD: return "Period";
    case SDL_SCANCODE_SLASH: return "Slash";
    case SDL_SCANCODE_SEMICOLON: return "Semicolon";
    default: return nullptr;
    }
}

// Controller button -> key for keyboard-only games.
const char *pad_key(int button)
{
    switch (button)
    {
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return "ArrowLeft";
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return "ArrowRight";
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return "ArrowUp";
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return "ArrowDown";
    case SDL_CONTROLLER_BUTTON_A: return "Enter";
    case SDL_CONTROLLER_BUTTON_B: return "Escape";
    case SDL_CONTROLLER_BUTTON_X: return "Space";
    case SDL_CONTROLLER_BUTTON_Y: return "ShiftLeft";
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return "PageUp";
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return "PageDown";
    case SDL_CONTROLLER_BUTTON_START: return "Escape";
    default: return nullptr;
    }
}

// Standard Gamepad mapping order -> SDL button (-1: trigger axis)
const int kStandard[17] = {SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
                           SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, -1, -2,
                           SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK,
                           SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
                           SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_GUIDE};

void audio_callback(void *user, Uint8 *stream, int len)
{
    static_cast<AudioMixer *>(user)->mix(reinterpret_cast<float *>(stream), len / static_cast<int>(sizeof(float) * 2));
}

struct Screen
{
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    int tex_w = 0, tex_h = 0;
    std::vector<std::uint8_t> composed;
    SDL_Rect dest{};

    ~Screen()
    {
        if (texture)
            SDL_DestroyTexture(texture);
        if (renderer)
            SDL_DestroyRenderer(renderer);
        if (window)
            SDL_DestroyWindow(window);
    }

    // canvas (premultiplied) over its background over the page background, opaque RGBA
    void compose(const Surface &s, const Color &page, const Color &canvas)
    {
        const int w = s.width(), h = s.height();
        composed.resize(static_cast<std::size_t>(w) * h * 4);
        // background = canvas bg over page bg
        float bg[3];
        const float ca = canvas.a;
        bg[0] = canvas.r * ca + page.r * (1 - ca);
        bg[1] = canvas.g * ca + page.g * (1 - ca);
        bg[2] = canvas.b * ca + page.b * (1 - ca);
        const int b0 = static_cast<int>(bg[0] * 255 + 0.5f), b1 = static_cast<int>(bg[1] * 255 + 0.5f),
                  b2 = static_cast<int>(bg[2] * 255 + 0.5f);
        const std::uint8_t *src = s.data();
        std::uint8_t *dst = composed.data();
        for (std::size_t i = 0, n = static_cast<std::size_t>(w) * h; i < n; ++i, src += 4, dst += 4)
        {
            const int inv = 255 - src[3];
            dst[0] = static_cast<std::uint8_t>(src[0] + (b0 * inv + 127) / 255);
            dst[1] = static_cast<std::uint8_t>(src[1] + (b1 * inv + 127) / 255);
            dst[2] = static_cast<std::uint8_t>(src[2] + (b2 * inv + 127) / 255);
            dst[3] = 255;
        }
    }

    void present(const Surface *s, const Color &page, const Color &canvas)
    {
        SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(page.r * 255), static_cast<Uint8>(page.g * 255),
                               static_cast<Uint8>(page.b * 255), 255);
        SDL_RenderClear(renderer);
        if (s && s->width() > 0 && s->height() > 0)
        {
            if (!texture || tex_w != s->width() || tex_h != s->height())
            {
                if (texture)
                    SDL_DestroyTexture(texture);
                tex_w = s->width(), tex_h = s->height();
                texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, tex_w, tex_h);
            }
            compose(*s, page, canvas);
            if (texture)
            {
                SDL_UpdateTexture(texture, nullptr, composed.data(), tex_w * 4);
                int ow = 0, oh = 0;
                SDL_GetRendererOutputSize(renderer, &ow, &oh);
                const double scale = std::min(static_cast<double>(ow) / tex_w, static_cast<double>(oh) / tex_h);
                dest.w = static_cast<int>(tex_w * scale);
                dest.h = static_cast<int>(tex_h * scale);
                dest.x = (ow - dest.w) / 2;
                dest.y = (oh - dest.h) / 2;
                SDL_RenderCopy(renderer, texture, nullptr, &dest);
            }
        }
        SDL_RenderPresent(renderer);
    }
};

struct KeyScript
{
    std::uint64_t frame;
    std::string code;
    bool down;
};

std::vector<KeyScript> parse_keys(const char *text)
{
    std::vector<KeyScript> out;
    if (!text)
        return out;
    std::stringstream in(text);
    std::string item;
    while (std::getline(in, item, ','))
    {
        const auto colon = item.find(':');
        if (colon == std::string::npos || item.size() < colon + 3)
            continue;
        const char sign = item.back();
        out.push_back({std::strtoull(item.c_str(), nullptr, 10), item.substr(colon + 1, item.size() - colon - 2), sign == '+'});
    }
    return out;
}

} // namespace

int run_html5(const GameProfile &profile, std::string &error)
{
    WebGame game;
    if (!inspect_game(profile.folder, game, error))
        return -1;
    platform::log("[html5] %s: %s (%s)%s", profile.title.c_str(), game.entry.c_str(), game.engine_name.c_str(),
                  game.webgl ? ", braucht WebGL" : "");
    if (game.webgl || game.threads)
        platform::log("[html5] Warnung: WebGL/WebAssembly-Threads gibt es in dieser Stufe noch nicht; das Spiel startet "
                      "vermutlich nicht");

    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0)
    {
        error = std::string("SDL konnte nicht starten: ") + SDL_GetError();
        return -1;
    }
    // --- stability: audio is optional; a console whose audio output does not start still plays ---
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        platform::log("[html5] kein Ton (SDL-Audio): %s", SDL_GetError());
    platform::log("[html5] stage: SDL ready (video %s, audio %s)", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "-",
                  SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "none");
    // --- end stability ---
    const bool console = platform::is_console();
    if (console)
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software"); // the PS5 SDL has only the software renderer
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    auto screen = std::make_unique<Screen>();
    screen->window = console ? SDL_CreateWindow(profile.title.c_str(), 0, 0, 1920, 1080, SDL_WINDOW_FULLSCREEN_DESKTOP)
                             : SDL_CreateWindow(profile.title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280,
                                                720, SDL_WINDOW_RESIZABLE);
    if (!screen->window)
    {
        error = std::string("Fenster fehlgeschlagen: ") + SDL_GetError();
        SDL_Quit();
        return -1;
    }
    screen->renderer = SDL_CreateRenderer(screen->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!screen->renderer)
        screen->renderer = SDL_CreateRenderer(screen->window, -1, SDL_RENDERER_SOFTWARE);
    if (!screen->renderer)
    {
        error = std::string("Renderer fehlgeschlagen: ") + SDL_GetError();
        screen.reset();
        SDL_Quit();
        return -1;
    }
    SDL_ShowCursor(console ? SDL_DISABLE : SDL_ENABLE);
    int out_w = 1920, out_h = 1080;
    SDL_GetRendererOutputSize(screen->renderer, &out_w, &out_h);

    const std::string root = profile.folder;
    AudioMixer mixer([&root](const std::string &rel) -> std::optional<std::string> {
        if (rel.empty() || !safe_relative_path(rel) || !fs::is_file(fs::join(root, rel)))
            return std::nullopt;
        return fs::read_file(fs::join(root, rel), 256u * 1024 * 1024);
    });
    SDL_AudioSpec want{}, have{};
    want.freq = AudioMixer::kRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = audio_callback;
    want.userdata = &mixer;
    const SDL_AudioDeviceID device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (device)
        SDL_PauseAudioDevice(device, 0);
    else
        platform::log("[html5] kein Ton: %s", SDL_GetError());

    SDL_GameController *pad = nullptr;
    for (int i = 0; i < SDL_NumJoysticks() && !pad; ++i)
        if (SDL_IsGameController(i))
            pad = SDL_GameControllerOpen(i);

    const char *frames_env = std::getenv("AKENO_HTML5_FRAMES");
    const std::uint64_t max_frames = frames_env ? std::strtoull(frames_env, nullptr, 10) : 0;
    const char *shot = std::getenv("AKENO_HTML5_SHOT");
    const auto keys = parse_keys(std::getenv("AKENO_HTML5_KEYS"));

    int code = 0;
    bool running = true;
    std::uint64_t total_frames = 0;
    while (running)
    {
        WebPage page;
        PageOptions options;
        options.root = root;
        options.entry = game.entry;
        options.data_dir = fs::join(profile.saves, "webdata");
        options.font = std::string(console ? "/app0/assets" : AKENO_ASSET_DIR) + "/fonts/Inter-Regular.ttf";
        options.view_width = out_w;
        options.view_height = out_h;
        options.audio = &mixer;
        if (!page.open(options, error))
        {
            code = -1;
            break;
        }
        const std::uint64_t start = SDL_GetTicks64();
        int stick_x = 0, stick_y = 0;
        bool create_down = false, options_down = false;
        while (running && !page.reload_requested())
        {
            const std::uint64_t frame_start = SDL_GetTicks64();
            SDL_Event e;
            while (SDL_PollEvent(&e))
            {
                switch (e.type)
                {
                case SDL_QUIT:
                    running = false;
                    break;
                case SDL_KEYDOWN:
                case SDL_KEYUP:
                    if (e.key.keysym.scancode == SDL_SCANCODE_F10)
                        running = false;
                    else if (const char *c = dom_code(e.key.keysym.scancode))
                        page.key(e.type == SDL_KEYDOWN, c);
                    break;
                case SDL_MOUSEMOTION:
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP:
                {
                    const Surface *s = page.display();
                    if (!s || screen->dest.w <= 0)
                        break;
                    const int mx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x;
                    const int my = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                    const double x = (mx - screen->dest.x) * static_cast<double>(s->width()) / screen->dest.w;
                    const double y = (my - screen->dest.y) * static_cast<double>(s->height()) / screen->dest.h;
                    const int button = e.type == SDL_MOUSEMOTION ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 2 : e.button.button == SDL_BUTTON_MIDDLE ? 1 : 0;
                    page.mouse(e.type == SDL_MOUSEMOTION ? "mousemove" : e.type == SDL_MOUSEBUTTONDOWN ? "mousedown" : "mouseup",
                               x, y, button);
                    break;
                }
                case SDL_MOUSEWHEEL:
                    page.mouse("wheel", 0, 0, -e.wheel.y * 100);
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!pad)
                        pad = SDL_GameControllerOpen(e.cdevice.which);
                    break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == e.cdevice.which)
                    {
                        SDL_GameControllerClose(pad);
                        pad = nullptr;
                        page.pad(0, false, nullptr, nullptr);
                    }
                    break;
                case SDL_CONTROLLERBUTTONDOWN:
                case SDL_CONTROLLERBUTTONUP:
                {
                    const bool down = e.type == SDL_CONTROLLERBUTTONDOWN;
                    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_BACK)
                        create_down = down;
                    if (e.cbutton.button == SDL_CONTROLLER_BUTTON_START)
                        options_down = down;
                    if (create_down && options_down)
                        running = false;
                    if (const char *k = pad_key(e.cbutton.button))
                        page.key(down, k, true);
                    break;
                }
                default:
                    break;
                }
            }
            if (pad)
            {
                float buttons[17], axes[4];
                for (int i = 0; i < 17; ++i)
                {
                    if (kStandard[i] == -1 || kStandard[i] == -2)
                        buttons[i] = SDL_GameControllerGetAxis(pad, kStandard[i] == -1 ? SDL_CONTROLLER_AXIS_TRIGGERLEFT
                                                                                        : SDL_CONTROLLER_AXIS_TRIGGERRIGHT) /
                                     32767.f;
                    else
                        buttons[i] = SDL_GameControllerGetButton(pad, static_cast<SDL_GameControllerButton>(kStandard[i]));
                }
                const SDL_GameControllerAxis ax[4] = {SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                                      SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY};
                for (int i = 0; i < 4; ++i)
                    axes[i] = std::max(-1.f, SDL_GameControllerGetAxis(pad, ax[i]) / 32767.f);
                page.pad(0, true, buttons, axes);
                // left stick as arrow keys (with hysteresis)
                auto stick = [&](float v, int &state, const char *neg, const char *pos) {
                    const int now = v < -0.5f ? -1 : v > 0.5f ? 1 : (std::fabs(v) < 0.3f ? 0 : state);
                    if (now == state)
                        return;
                    if (state)
                        page.key(false, state < 0 ? neg : pos, true);
                    if (now)
                        page.key(true, now < 0 ? neg : pos, true);
                    state = now;
                };
                stick(axes[0], stick_x, "ArrowLeft", "ArrowRight");
                stick(axes[1], stick_y, "ArrowUp", "ArrowDown");
            }
            for (const auto &k : keys)
                if (k.frame == total_frames)
                    page.key(k.down, k.code);
            page.frame(static_cast<double>(SDL_GetTicks64() - start));
            ++total_frames;
            if (page.exit_requested())
                running = false;
            screen->present(page.display(), page.page_background, page.canvas_background);
            // 60 frames per second when the renderer does not wait for the display
            const std::uint64_t spent = SDL_GetTicks64() - frame_start;
            if (spent < 16)
                SDL_Delay(static_cast<Uint32>(16 - spent));
            if (max_frames && total_frames >= max_frames)
            {
                if (shot && page.display())
                {
                    ui::Pixels px;
                    px.width = screen->tex_w;
                    px.height = screen->tex_h;
                    px.rgba.resize(static_cast<std::size_t>(px.width) * px.height);
                    std::memcpy(px.rgba.data(), screen->composed.data(), px.rgba.size() * 4);
                    fs::write_atomic(shot, ui::encode_png(px));
                    platform::log("[html5] Bild %s (%dx%d)", shot, px.width, px.height);
                }
                running = false;
            }
        }
        page.close();
        if (page.reload_requested() && running)
            platform::log("[html5] die Seite lädt neu");
    }
    if (device)
        SDL_CloseAudioDevice(device);
    if (pad)
        SDL_GameControllerClose(pad);
    screen.reset();
    SDL_Quit();
    platform::log("[html5] beendet nach %llu Bildern", static_cast<unsigned long long>(total_frames));
    return code;
}

} // namespace akeno::play
#endif // AKENO_WITH_HTML5
