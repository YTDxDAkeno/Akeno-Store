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
#include <string>
#include <vector>

namespace
{

// First start on the console: integer scaling (320x240 -> 1280x960 on a 1080p screen,
// sharp pixels) instead of the desktop default "Nearest" (4.5x, uneven pixels). Written
// only when the player has no config.ini yet, so a choice made in the settings menu stays.
void seed_console_config(const std::string &config)
{
    const std::string path = config + "/config.ini";
    if (std::ifstream(path).good())
        return;
    std::ofstream out(path);
    out << "[Video]\nScalingMode=integer\n";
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
