// Akeno Gaming Hub - play mode side of the Ren'Py runtime (Ren'Py 8.5, MIT, on CPython 3.12).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Akeno runs the game's game/ folder with its own pinned Ren'Py 8 engine, not with the renpy/
// and lib/ the game ships (those are Windows/Linux/macOS binaries). Ren'Py keeps older scripts
// working itself: it reads config.script_version and switches on its compatibility settings.
// Ren'Py 6/7 games (Python 2.7) are refused by detection (runtimes.cpp renpy_game).
// Saves go to the profile's saves folder (--savedir). Ren'Py writes its compiled scripts
// (.rpyc) and caches into game/ like on every platform; library games are Akeno's own copies.
// profile.arguments are passed on (Ren'Py commands such as "test <testcase>" for the host test).
#ifdef AKENO_WITH_RENPY
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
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
#include "play/host/akeno_host.h"
extern "C" int akeno_renpy_main(int argc, char **argv); // CPython + Ren'Py for the console (not built yet)
#endif

namespace akeno::play
{

int run_renpy(const GameProfile &profile, std::string &error)
{
    if (!fs::is_dir(fs::join(profile.folder, "game")))
    {
        error = "Der Ren'Py-Ordner game/ fehlt: " + profile.folder;
        return -1;
    }
    fs::make_dirs(profile.saves);
    platform::log("[play] Ren'Py for %s (saves %s)", profile.folder.c_str(), profile.saves.c_str());
    std::vector<std::string> args{"renpy", profile.folder, "--savedir", profile.saves};
    for (const std::string &word : split(profile.arguments, ' '))
        if (!word.empty())
            args.push_back(word);
#ifdef AKENO_HOST
    // Host test path: Ren'Py 8.5 from tools/renpy.sh with the pinned CPython in its own process.
    args[0] = AKENO_RENPY_MAIN;
    args.insert(args.begin(), AKENO_RENPY_PYTHON);
    std::vector<char *> argv;
    for (std::string &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, profile.folder.c_str());
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, AKENO_RENPY_PYTHON, &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        error = "Ren'Py fehlt (native/tools/renpy.sh host): " AKENO_RENPY_PYTHON;
        return -1;
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#else
    const AkenoHostGame session{"renpy", profile.id.c_str(), profile.title.c_str(), profile.folder.c_str(),
                                profile.saves.c_str()};
    if (akeno_host_begin(&session) != 0)
    {
        error = akeno_host_error();
        return -1;
    }
    std::vector<char *> argv;
    for (std::string &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    const int code = akeno_renpy_main(static_cast<int>(args.size()), argv.data());
    akeno_host_end();
#endif
    platform::log("[play] Ren'Py ended with %d", code);
    if (code != 0)
        error = "Ren'Py wurde mit Code " + std::to_string(code) + " beendet";
    return code == 0 ? 0 : -1;
}

} // namespace akeno::play
#endif
