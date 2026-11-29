// Akeno Gaming Hub - EasyRPG Player as Akeno's integrated RPG Maker 2000/2003 runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Built with EasyRPG's own flags (C++17, exceptions, RTTI) into libakeno-easyrpg.a by
// native/tools/easyrpg.sh, so Akeno's core keeps its flags. The player opens its SDL2
// window full screen, reads the DualSense through SDL's game controller API
// (akeno_input_buttons.cpp) and plays WAV, MIDI, OGG Vorbis and MP3 through SDL audio,
// all inside Akeno's own title.
#include "output.h"
#include "player.h"

#include <SDL.h>

#include <exception>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// Implemented in Akeno (play/easyrpg_backend.cpp): the player's messages go to akeno.log too,
// so a console test shows how far a game got even when the player's own log file is lost.
extern "C" void akeno_easyrpg_log(int level, const char *message);

namespace
{

void forward_log(LogLevel level, std::string const &message, LogCallbackUserData)
{
    akeno_easyrpg_log(static_cast<int>(level), message.c_str());
}

// First start on the console: integer scaling (320x240 -> 1280x960 on a 1080p screen,
// sharp pixels) instead of the desktop default "Nearest" (4.5x, uneven pixels). Written
// only when the player has no config.ini yet, so a choice made in the settings menu stays.
void seed_console_config(const std::string &config)
{
    const std::string path = config + "/config.ini";
    std::string text;
    {
        std::ifstream in(path);
        if (in.good())
            text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (text.empty())
        text = "[Video]\nScalingMode=integer\n";
    // The console has no window focus in the desktop sense: the player must never pause itself
    // waiting for a "focus gained" event that may not come. Added to existing files as well.
    if (text.find("PauseWhenFocusLost") == std::string::npos)
    {
        const std::size_t video = text.find("[Video]");
        if (video == std::string::npos)
            text = "[Video]\nPauseWhenFocusLost=0\n" + text;
        else
            text.insert(text.find('\n', video) == std::string::npos ? text.size() : text.find('\n', video) + 1,
                        "PauseWhenFocusLost=0\n");
    }
    std::ofstream(path) << text;
}

} // namespace

extern "C" int akeno_easyrpg_run(const char *game, const char *saves, const char *config, const char *rtp,
                                 const char *encoding, int fullscreen, int console)
{
    std::vector<std::string> args = {"easyrpg-player", "--project-path", game,   "--save-path",
                                     saves,            "--config-path",  config, fullscreen ? "--fullscreen" : "--window",
                                     "--no-log-color", "--log-file", std::string(config) + "/EasyRPG-Player.log"};
    if (rtp && *rtp)
        args.insert(args.end(), {"--rtp-path", rtp});
    if (encoding && *encoding)
        args.insert(args.end(), {"--encoding", encoding});
    if (console)
        seed_console_config(config);
    Output::SetLogCallback(forward_log);
    if (console)
        Output::SetLogLevel(LogLevel::Debug); // startup steps (window, renderer, audio, files) in akeno.log
    try
    {
        Player::Init(std::move(args));
        // The player shows the mouse pointer on desktop systems; Akeno's PS5 SDL would draw
        // it as a software pointer over the game. There is no mouse on the console.
        if (console)
            SDL_ShowCursor(SDL_DISABLE);
        Player::Run();
    }
    catch (const std::exception &error)
    {
        Output::Warning("Akeno: the player stopped: {}", error.what());
        return -2;
    }
    return Player::exit_code;
}
