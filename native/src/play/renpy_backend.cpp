// Akeno Gaming Hub - play mode side of the Ren'Py runtime: Ren'Py 8.5 (MIT, CPython 3.12) for Ren'Py 8 games and
// Ren'Py 7.8.7 (MIT, CPython 2.7.18, pygame_sdl2) for Ren'Py 6.99 and 7.x games.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Akeno runs the game's game/ folder with its own pinned Ren'Py engine, not with the renpy/ and lib/ the game ships
// (those are Windows/Linux/macOS binaries). The game's own version (engines::renpy_version: renpy/vc_version.py,
// renpy/__init__.py, lib/) picks the engine (engines::renpy_engine): 8.x -> Ren'Py 8 (AKENO_WITH_RENPY), 6.x/7.x ->
// Ren'Py 7 (AKENO_WITH_RENPY7). Ren'Py keeps older scripts working itself (config.script_version).
// Saves go to the profile's saves folder (--savedir). Ren'Py writes its compiled scripts (.rpyc) and caches into
// game/ like on every platform; library games are Akeno's own copies.
// profile.arguments are passed on (Ren'Py commands such as "test <testcase>" for the host test).
#if defined(AKENO_WITH_RENPY) || defined(AKENO_WITH_RENPY7)
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/library.hpp"
#include "runtime/engines.hpp"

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
#include <SDL.h>
#ifdef AKENO_WITH_RENPY
extern "C" int akeno_renpy_main(int argc, char **argv); // CPython 3 + Ren'Py 8 for the console (not built yet)
#endif
#ifdef AKENO_WITH_RENPY7
extern "C" int akeno_renpy7_main(const char *engine, const char *game, const char *saves, int (*should_return)(void),
                                 void (*log_line)(const char *)); // src/play/renpy/renpy7_main.c
#endif
#endif

namespace akeno::play
{

namespace
{

#ifdef AKENO_HOST
// Host test path: the engine's program in its own process, in the game's folder.
int spawn_and_wait(const std::string &program, std::vector<std::string> &args, const std::string &folder,
                   std::string &error)
{
    std::vector<char *> argv;
    for (std::string &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, folder.c_str());
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, program.c_str(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        error = "Ren'Py fehlt: " + program;
        return -1;
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif

#if defined(AKENO_WITH_RENPY7) && !defined(AKENO_HOST)
void log_renpy7(const char *line) { platform::log("%s", line); }
#endif

} // namespace

int run_renpy(const GameProfile &profile, std::string &error)
{
    if (!fs::is_dir(fs::join(profile.folder, "game")))
    {
        error = "Der Ren'Py-Ordner game/ fehlt: " + profile.folder;
        return -1;
    }
    fs::make_dirs(profile.saves);
    // --- Ren'Py 7 runtime: version selection ---
    std::string engine = "renpy8";
    std::string version = "unbekannt";
    if (const auto found = engines::renpy_version(profile.folder))
    {
        engine = engines::renpy_engine(*found);
        version = std::to_string(found->major) + "." + std::to_string(found->minor) + "." + std::to_string(found->patch);
    }
    platform::log("[play] Ren'Py %s for %s with %s (saves %s)", version.c_str(), profile.folder.c_str(),
                  engine.c_str(), profile.saves.c_str());
#ifndef AKENO_WITH_RENPY7
    if (engine == "renpy7")
    {
        error = "Ren'Py " + version + " läuft mit Python 2.7; die Ren'Py-7-Laufzeit ist in diesem Build nicht enthalten";
        return -1;
    }
#endif
#ifndef AKENO_WITH_RENPY
    if (engine == "renpy8")
    {
        error = "Ren'Py " + version + " braucht Ren'Py 8 (Python 3); dieser Build enthält nur Ren'Py 7";
        return -1;
    }
#endif
    // --- end Ren'Py 7 runtime ---
    std::vector<std::string> args{"renpy", profile.folder, "--savedir", profile.saves};
    std::vector<std::string> extra;
    for (const std::string &word : split(profile.arguments, ' '))
        if (!word.empty())
            extra.push_back(word);
    int code = -1;
#ifdef AKENO_HOST
#ifdef AKENO_WITH_RENPY7
    if (engine == "renpy7")
    {
        // akeno-renpy7 <engine folder> <game> <saves>; Ren'Py commands through AKENO_RENPY_COMMAND
        std::string command;
        for (const std::string &word : extra)
            command += (command.empty() ? "" : " ") + word;
        setenv("AKENO_RENPY_COMMAND", command.c_str(), 1);
        std::vector<std::string> argv7{AKENO_RENPY7_BIN, AKENO_RENPY7_ENGINE, profile.folder, profile.saves};
        code = spawn_and_wait(AKENO_RENPY7_BIN, argv7, profile.folder, error);
        unsetenv("AKENO_RENPY_COMMAND");
    }
#endif
#ifdef AKENO_WITH_RENPY
    if (engine == "renpy8")
    {
        // Ren'Py 8.5 from tools/renpy.sh with the pinned CPython in its own process.
        args.insert(args.end(), extra.begin(), extra.end());
        args[0] = AKENO_RENPY_MAIN;
        args.insert(args.begin(), AKENO_RENPY_PYTHON);
        code = spawn_and_wait(AKENO_RENPY_PYTHON, args, profile.folder, error);
    }
#endif
    if (code == -1 && !error.empty())
        return -1;
#else
    const AkenoHostGame session{"renpy", profile.id.c_str(), profile.title.c_str(), profile.folder.c_str(),
                                profile.saves.c_str()};
    if (akeno_host_begin(&session) != 0)
    {
        error = akeno_host_error();
        return -1;
    }
#ifdef AKENO_WITH_GL
    // Ren'Py draws only with GL (gl2): pygame_sdl2 opens its window through ps5-opengl's SDL driver.
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "ps5gl");
#endif
#ifdef AKENO_WITH_RENPY7
    if (engine == "renpy7")
    {
        const std::string folder = "/app0/assets/renpy7"; // packed by ps5/build.sh (AKENO_RENPY=1)
        if (!fs::is_file(fs::join(folder, "akeno_boot.py")))
            error = "Der Ren'Py-7-Motor fehlt im Titel: " + folder;
        else
            code = akeno_renpy7_main(folder.c_str(), profile.folder.c_str(), profile.saves.c_str(),
                                     akeno_host_should_return, log_renpy7);
    }
#endif
#ifdef AKENO_WITH_RENPY
    if (engine == "renpy8")
    {
        args.insert(args.end(), extra.begin(), extra.end());
        std::vector<char *> argv;
        for (std::string &arg : args)
            argv.push_back(arg.data());
        argv.push_back(nullptr);
        code = akeno_renpy_main(static_cast<int>(args.size()), argv.data());
    }
#endif
    akeno_host_end();
    if (!error.empty())
        return -1;
#endif
    platform::log("[play] Ren'Py ended with %d", code);
    if (code != 0)
        error = "Ren'Py wurde mit Code " + std::to_string(code) + " beendet";
    return code == 0 ? 0 : -1;
}

} // namespace akeno::play
#endif
