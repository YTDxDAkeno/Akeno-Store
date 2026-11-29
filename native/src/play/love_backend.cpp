// Akeno Gaming Hub - play mode side of the Lua runtime (LÖVE 11.5, zlib licence).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// LÖVE takes the game as its one argument: a folder with main.lua, a .love file, or a fused
// Windows program (love.exe with the game's ZIP appended; LÖVE's PhysFS mounts the ZIP part).
// Saves: LÖVE writes to $XDG_DATA_HOME/love/<identity>; Akeno points XDG_DATA_HOME at the
// profile's saves folder so they stay with the game's library entry. The game folder is never
// written to. Only built with AKENO_WITH_LOVE and only entered for a "love" profile in play mode.
#ifdef AKENO_WITH_LOVE
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/host/akeno_host.h"
#include "play/library.hpp"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef AKENO_HOST
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#else
extern "C" int akeno_love_main(int argc, char **argv); // the console archive (not built yet)
#endif

namespace akeno::play
{

int run_love(const GameProfile &profile, std::string &error)
{
    // The .love or fused program (profile.program, relative), else the folder with main.lua.
    const std::string game = profile.program.empty() ? profile.folder : fs::join(profile.folder, profile.program);
    if (!fs::exists(game))
    {
        error = "Das LÖVE-Spiel fehlt: " + game;
        return -1;
    }
    fs::make_dirs(profile.saves);
    platform::log("[play] LÖVE for %s (saves %s)", game.c_str(), profile.saves.c_str());
#ifdef AKENO_HOST
    // Host test path: the pinned LÖVE build from tools/love.sh in its own process.
    std::vector<char *> argv{const_cast<char *>(AKENO_LOVE_BIN), const_cast<char *>(game.c_str()), nullptr};
    std::vector<std::string> variables{"XDG_DATA_HOME=" + profile.saves};
    for (char **variable = environ; *variable; ++variable)
        if (std::strncmp(*variable, "XDG_DATA_HOME=", 14) != 0)
            variables.emplace_back(*variable);
    std::vector<char *> envp;
    for (std::string &variable : variables)
        envp.push_back(variable.data());
    envp.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, profile.folder.c_str());
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, AKENO_LOVE_BIN, &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        error = "LÖVE fehlt (native/tools/love.sh host): " AKENO_LOVE_BIN;
        return -1;
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#else
    // Console: LÖVE runs in this process on Akeno's SDL; the host layer selects the "ps5gl" video
    // driver (GL builds) before LÖVE opens its GL window, and owns the saves folder.
    const AkenoHostGame session{"love", profile.id.c_str(), profile.title.c_str(), profile.folder.c_str(),
                                profile.saves.c_str()};
    if (akeno_host_begin(&session) != 0)
    {
        error = akeno_host_error();
        return -1;
    }
    ::setenv("XDG_DATA_HOME", profile.saves.c_str(), 1);
    char name[] = "love";
    std::string path = game;
    char *argv[] = {name, path.data(), nullptr};
    const int code = akeno_love_main(2, argv);
    akeno_host_end();
#endif
    platform::log("[play] LÖVE ended with %d", code);
    if (code != 0)
        error = "LÖVE wurde mit Code " + std::to_string(code) + " beendet";
    return code == 0 ? 0 : -1;
}

} // namespace akeno::play
#endif
