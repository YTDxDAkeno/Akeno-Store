// Akeno Gaming Hub - play mode side of the integrated EasyRPG runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef AKENO_WITH_EASYRPG
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/library.hpp"
#include "play/rpgmaker.hpp"

#include <SDL.h>

extern "C" int akeno_easyrpg_run(const char *game, const char *saves, const char *config, const char *rtp,
                                 const char *encoding, int fullscreen, int console);

extern "C" void akeno_easyrpg_log(int level, const char *message)
{
    static const char *const names[] = {"Fehler", "Warnung", "Info", "Debug"};
    akeno::platform::log("[easyrpg] %s: %s", level >= 0 && level < 4 ? names[level] : "?", message ? message : "");
}

namespace akeno::play
{

int run_easyrpg(const GameProfile &profile, std::string &error)
{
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
