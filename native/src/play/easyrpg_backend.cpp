// Akeno Gaming Hub - play mode side of the integrated EasyRPG runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef AKENO_WITH_EASYRPG
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/library.hpp"
#include "play/rpgmaker.hpp"

#include <SDL.h>

extern "C" int akeno_easyrpg_run(const char *game, const char *saves, const char *config, const char *rtp,
                                 const char *encoding, int fullscreen, int console);

namespace
{
std::string current_game; // the library id play mode runs, for the error hand-back below
}

extern "C" void akeno_easyrpg_log(int level, const char *message)
{
    static const char *const names[] = {"Fehler", "Warnung", "Info", "Debug"};
    akeno::platform::log("[easyrpg] %s: %s", level >= 0 && level < 4 ? names[level] : "?", message ? message : "");
    // A player error ends with "press any key" on a console that has no stdin, then exit(), which
    // gets a PS5 title killed: a black screen without end (console test 29.11.2026). On the console
    // Akeno takes over here: the reason goes to play-error.txt and the hub shows it.
    if (level == 0 && akeno::platform::is_console() && !current_game.empty())
    {
        using namespace akeno;
        const std::string launch = fs::join(platform::data_dir(), "launch");
        fs::make_dirs(launch);
        fs::write_atomic(fs::join(launch, "play-error.txt"),
                         current_game + "\nDer RPG-Maker-Player meldet: " + std::string(message ? message : "") + "\n");
        guard::mark_clean_exit(); // a game error, not a crashed runtime
        platform::restart({"--return=" + current_game});
        platform::quit();
    }
}

namespace akeno::play
{

int run_easyrpg(const GameProfile &profile, std::string &error)
{
    current_game = profile.id;
    const std::string config = fs::join(library_dir(profile.id), "config");
    fs::make_dirs(config);
    // The RTP of the game's engine, when the user copied it to <data>/rtp/2000 or /2003
    // (the folder holding CharSet/, System/ ...; it may sit one or two levels deeper).
    const rpgmaker::RtpStatus rtp = rpgmaker::rtp_status(profile);
    platform::log("[play] RPG Maker %d, %s", rtp.engine, rtp.summary.c_str());
    if (platform::is_console())
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software"); // the PS5 SDL has only the software renderer
    const bool console = platform::is_console();
    // Encoding "": the player reads RPG_RT.ini or detects the code page (akeno_codepage).
    const int code = akeno_easyrpg_run(profile.folder.c_str(), profile.saves.c_str(), config.c_str(),
                                       rtp.root.c_str(), "", console ? 1 : 0, console ? 1 : 0);
    platform::log("[play] EasyRPG ended with %d", code);
    if (code < 0)
        error = "Der RPG-Maker-Player wurde mit einem Fehler beendet (Protokoll: " + config + ")";
    return code;
}

} // namespace akeno::play
#endif
