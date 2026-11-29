// Akeno Gaming Hub - play mode side of the integrated Linux x86-64 runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Turns a library profile into one run of the loader (src/play/linux): the guest's "/" is <library>/<id>/root, the game's
// folder is /game, its saves are the home folder (/home/akeno; PokeMMO: /game/config), the C++ runtime Akeno ships is /lib.
// The loader writes its log through Akeno's log ("[linux]" lines); audio of the virtual OpenAL goes out through SDL2. When
// the program ends, play::run returns and main() restarts the hub (--return=<id>).
#ifdef AKENO_WITH_LINUX
#include "akeno_linux.h"
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/library.hpp"
#include "runtime/linux_elf.hpp"
#include "runtime/pokemmo.hpp"

#include <SDL.h>

#include <string>
#include <vector>

#ifndef AKENO_LINUX_CXX_DIR
#define AKENO_LINUX_CXX_DIR "" // where the title keeps libstdc++.so.6 and libgcc_s.so.1 (the guest's /lib)
#endif

namespace akeno::play
{

namespace
{

std::string current_game;

void log_line(const char *line) { platform::log("[linux] %s", line); }

// ---- audio: the OpenAL mixer's 48 kHz stereo blocks into an SDL2 queue
SDL_AudioDeviceID audio_device = 0;
unsigned audio_frames = 0;
int audio_open(unsigned frames)
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
        return -1;
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = static_cast<Uint16>(frames);
    audio_device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!audio_device)
    {
        platform::log("[linux] audio: %s", SDL_GetError());
        return -1;
    }
    audio_frames = frames;
    SDL_PauseAudioDevice(audio_device, 0);
    return 1;
}
int audio_write(int, const int16_t *frames)
{
    const Uint32 bytes = audio_frames * 4;
    // Keeps about three blocks queued: paces the mixer. An output that stopped taking data (the
    // console's audio port gone) must not hang the game: after about a second the block is dropped.
    static bool stalled = false;
    for (int waited = 0; SDL_GetQueuedAudioSize(audio_device) > bytes * 3; ++waited)
    {
        if (stalled || waited >= 500)
        {
            if (!stalled)
                platform::log("[linux] audio: the output takes no data, blocks are dropped");
            stalled = true;
            return 0;
        }
        SDL_Delay(2);
    }
    stalled = false;
    return SDL_QueueAudio(audio_device, frames, bytes) == 0 ? 0 : -1;
}
void audio_close(int)
{
    if (audio_device)
        SDL_CloseAudioDevice(audio_device);
    audio_device = 0;
}

// ---- controller: the first SDL game controller in the pad library's terms (PokeMMO's SDL3 adapter reads it)
SDL_GameController *pad = nullptr;
bool pad_read(PlatformPad *out)
{
    if (!pad)
    {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
            return false;
        for (int i = 0; i < SDL_NumJoysticks() && !pad; ++i)
            if (SDL_IsGameController(i))
                pad = SDL_GameControllerOpen(i);
        if (!pad)
            return false;
    }
    SDL_GameControllerUpdate();
    static const struct
    {
        SDL_GameControllerButton button;
        uint32_t bit;
    } map[] = {{SDL_CONTROLLER_BUTTON_A, PLATFORM_PAD_CROSS},           {SDL_CONTROLLER_BUTTON_B, PLATFORM_PAD_CIRCLE},
               {SDL_CONTROLLER_BUTTON_X, PLATFORM_PAD_SQUARE},          {SDL_CONTROLLER_BUTTON_Y, PLATFORM_PAD_TRIANGLE},
               {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, PLATFORM_PAD_L1},   {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, PLATFORM_PAD_R1},
               {SDL_CONTROLLER_BUTTON_LEFTSTICK, PLATFORM_PAD_L3},      {SDL_CONTROLLER_BUTTON_RIGHTSTICK, PLATFORM_PAD_R3},
               {SDL_CONTROLLER_BUTTON_START, PLATFORM_PAD_OPTIONS},     {SDL_CONTROLLER_BUTTON_DPAD_UP, PLATFORM_PAD_UP},
               {SDL_CONTROLLER_BUTTON_DPAD_DOWN, PLATFORM_PAD_DOWN},    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, PLATFORM_PAD_LEFT},
               {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, PLATFORM_PAD_RIGHT},  {SDL_CONTROLLER_BUTTON_TOUCHPAD, PLATFORM_PAD_TOUCHPAD}};
    out->connected = SDL_GameControllerGetAttached(pad);
    for (const auto &entry : map)
        if (SDL_GameControllerGetButton(pad, entry.button))
            out->buttons |= entry.bit;
    const auto stick = [&](SDL_GameControllerAxis axis) {
        return static_cast<uint8_t>((SDL_GameControllerGetAxis(pad, axis) + 32768) >> 8);
    };
    const auto trigger = [&](SDL_GameControllerAxis axis) {
        return static_cast<uint8_t>(SDL_GameControllerGetAxis(pad, axis) >> 7);
    };
    out->lx = stick(SDL_CONTROLLER_AXIS_LEFTX), out->ly = stick(SDL_CONTROLLER_AXIS_LEFTY);
    out->rx = stick(SDL_CONTROLLER_AXIS_RIGHTX), out->ry = stick(SDL_CONTROLLER_AXIS_RIGHTY);
    out->l2 = trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT), out->r2 = trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    if (out->l2 > 32)
        out->buttons |= PLATFORM_PAD_L2;
    if (out->r2 > 32)
        out->buttons |= PLATFORM_PAD_R2;
    return true;
}

[[noreturn]] void quit()
{
    platform::log("[linux] the game ended the title (%s)", current_game.c_str());
    guard::mark_clean_exit(); // the game ended normally; the process ends here (play/guard.hpp)
    platform::restart({"--return=" + current_game});
    platform::quit();
}

std::string join_dirs(const std::vector<std::string> &dirs)
{
    std::string out;
    for (const std::string &dir : dirs)
        out += (out.empty() ? "" : ":") + dir;
    return out;
}

} // namespace

int run_linux(const GameProfile &profile, std::string &error)
{
    current_game = profile.id;
    const bool pokemmo = profile.engine == "pokemmo";
    if (pokemmo)
        if (const std::string blocker = pokemmo::play_blocker(profile, akenoLinuxHasGl()); !blocker.empty())
        {
            error = blocker;
            return -1;
        }
    const std::string program_rel = !profile.program.empty() ? profile.program : pokemmo ? pokemmo::kProgram : "";
    std::string program = program_rel.empty() ? linuxelf::find_program(profile.folder) : fs::join(profile.folder, program_rel);
    if (program.empty() || !fs::is_file(program))
    {
        error = "Im Spielordner wurde kein Linux-Programm gefunden: " + profile.folder;
        return -1;
    }
    const linuxelf::Check check = linuxelf::check_program(program, profile.folder, linuxelf::provided_by_build());
    platform::log("[linux] %s: %s", program.c_str(), check.summary.c_str());
    if (check.verdict == linuxelf::Verdict::Unsupported)
    {
        error = check.summary;
        return -1;
    }
    const std::string relative = program.substr(profile.folder.size() + 1);
    const std::string root = fs::join(library_dir(profile.id), "root");
    fs::make_dirs(root);
    fs::make_dirs(profile.saves);

    // Guest folders: bundled libraries (as the check found them), then the C++ runtime Akeno ships.
    std::vector<std::string> libraries;
    for (const std::string &dir : check.library_dirs)
        libraries.push_back(dir == "." ? "/game" : "/game/" + dir);
    std::vector<std::pair<std::string, std::string>> mounts = {{"/game", profile.folder}};
    if (pokemmo)
    {
        mounts.push_back({"/game/config", profile.saves});
        mounts.push_back({"/game/roms", pokemmo::roms_dir()});
        fs::make_dirs(pokemmo::roms_dir());
    }
    else
        mounts.push_back({"/home/akeno", profile.saves}); // the home folder holds what a Linux game saves (~/.local/share ...)
    const std::string cxx = AKENO_LINUX_CXX_DIR;
    if (!cxx.empty() && fs::is_dir(cxx))
    {
        mounts.push_back({"/lib", cxx});
        libraries.push_back("/lib");
    }
    const std::string library_path = join_dirs(libraries);
    const std::string guest_program = "/game/" + relative;
    const std::string working = pokemmo || relative.find('/') == std::string::npos ? std::string("/game") : "/game/" + fs::parent(relative);

    std::vector<std::string> argument_storage = pokemmo ? pokemmo::client_options() : std::vector<std::string>();
    std::vector<const char *> arguments;
    for (const std::string &argument : argument_storage)
        arguments.push_back(argument.c_str());
    arguments.push_back(nullptr);

    AkenoLinuxRun run{};
    run.root = root.c_str();
    run.program = program.c_str();
    run.guest_program = guest_program.c_str();
    run.program_name = pokemmo ? "PokeMMO" : nullptr;
    run.working_directory = working.c_str();
    run.library_path = library_path.c_str();
    for (const auto &mount : mounts)
        if (run.mounts < AKENO_LINUX_MOUNTS)
        {
            run.mount_guest[run.mounts] = mount.first.c_str();
            run.mount_native[run.mounts] = mount.second.c_str();
            ++run.mounts;
        }
    run.arguments = arguments.data();
    run.environment = nullptr;
    run.environment_count = 0;
    run.entry = pokemmo ? 1 : 0; // PokeMMO: its exported main, as PokeMMO Prospero runs it
    run.openal = true;
    run.sdl2 = !pokemmo; // the virtual libSDL2-2.0.so.0 (Akeno's SDL2); PokeMMO brings SDL3 through its adapters
    run.pokemmo_adapters = pokemmo;

    AkenoLinuxHooks hooks{};
    hooks.log = log_line;
    hooks.audio_open = audio_open;
    hooks.audio_write = audio_write;
    hooks.audio_close = audio_close;
    hooks.pad_read = pad_read;
    hooks.quit = quit;
    akenoLinuxSetHooks(&hooks);
    platform::log("[linux] start %s as %s (cwd %s, libraries %s)", program.c_str(), guest_program.c_str(), working.c_str(),
                  library_path.c_str());
    char failure[256] = "";
    const int status = akenoLinuxRun(&run, failure, sizeof failure);
    platform::log("[linux] %s ended with %d %s", profile.id.c_str(), status, failure);
    if (status < 0)
        error = std::string("Das Linux-Programm wurde mit einem Fehler beendet (") + failure +
                "). Details stehen in Akenos Protokoll unter [linux].";
    return status;
}

} // namespace akeno::play
#endif
