// Akeno Gaming Hub - play mode side of the Windows runtime.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// PS5: Wine's PS5 side from the shared "wine" component runs the profile's program inside
// this process (src/play/windows/akeno_wine.c, from Prospero Win 0.3.0). One program per
// process: when it ends, the title restarts into the hub (or goes to the home screen when a
// home-screen tile started it), as Prospero Win restarts into its launcher.
// Linux host (a test path only): the system's own wine, if installed, runs the program.
#ifdef AKENO_WITH_WINE
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/components.hpp"
#include "play/guard.hpp"
#include "play/library.hpp"
#include "play/play.hpp"
#include "play/wine_launch.hpp"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef AKENO_HOST
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#else
#include "play/windows/akeno_wine.h"
#endif

namespace akeno::play
{

namespace
{

#ifndef AKENO_HOST
std::string game_id;
bool to_hub = true;
std::FILE *wine_log = nullptr;

void log_line(const char *line)
{
    if (wine_log)
    {
        std::fputs(line, wine_log);
        std::fputc('\n', wine_log);
        std::fflush(wine_log);
    }
    // Akeno's own log keeps the runtime's status lines and, for console tests, the first 200 of
    // Wine's own lines (errors and fixmes say where a game stops); the full output is in wine.log.
    static int mirrored = 0;
    if (std::strncmp(line, "akeno-wine", 10) == 0)
        platform::log("[wine] %s", line);
    else if (mirrored < 200)
    {
        ++mirrored;
        platform::log("[wine-out] %s", line);
    }
}

[[noreturn]] void leave(const char *reason)
{
    platform::log("[wine] %s ended (%s)", game_id.c_str(), reason);
    if (wine_log)
        std::fflush(wine_log);
    guard::mark_clean_exit(); // --- guard: this runtime ends the process itself (play/guard.hpp)
    if (to_hub)
        platform::restart({"--return=" + game_id}); // returns only when that failed
    platform::quit();
}
#endif

} // namespace

int run_windows(const GameProfile &profile, std::string &error)
{
#ifdef AKENO_HOST
    WineLaunch launch;
    if (!prepare_wine_launch(profile, launch, error, false))
        return -1;
    // The host's Wine creates its prefix itself on the first start.
    fs::make_dirs(launch.prefix);
    const std::string prefix = "WINEPREFIX=" + launch.prefix;
    std::vector<std::string> args{"wine", launch.program_host};
    args.insert(args.end(), launch.arguments.begin(), launch.arguments.end());
    std::vector<char *> argv, envp;
    for (std::string &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    for (char **e = environ; e && *e; ++e)
        if (std::strncmp(*e, "WINEPREFIX=", 11) != 0)
            envp.push_back(*e);
    envp.push_back(const_cast<char *>(prefix.c_str()));
    envp.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, launch.workdir.c_str());
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, "wine", &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        error = "Auf diesem Linux-Host ist kein wine installiert (Windows-Spiele laufen in Akeno auf der PS5 mit "
                "Wine aus Prospero Win)";
        return -1;
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    platform::log("[wine] host wine ended with %d", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 0;
#else
    static WineLaunch launch; // Wine reads these strings until the process ends
    if (!prepare_wine_launch(profile, launch, error, true))
        return -1;
    game_id = profile.id;
    // As main() does after a runtime returns: back to the hub when it started the game.
    to_hub = current_request().from_hub;
    fs::make_dirs(launch.logs);
    fs::make_dirs(launch.cache);
    const std::string log_path = fs::join(launch.logs, "wine.log");
    std::rename(log_path.c_str(), fs::join(launch.logs, "wine.previous.log").c_str());
    wine_log = std::fopen(log_path.c_str(), "w");
    static std::string input_dir;
    input_dir = fs::join(components_root(), "wine-input");
    akeno_wine_config config{};
    config.ntdll = launch.ntdll.c_str();
    config.runtime = launch.runtime.c_str();
    config.prefix = launch.prefix.c_str();
    config.profile = launch.profile_text.c_str();
    config.profile_length = launch.profile_text.size();
    config.workdir = launch.workdir.c_str();
    config.input_dir = input_dir.c_str();
    config.cache = launch.cache.c_str();
    config.log = log_line;
    config.leave = leave;
    platform::log("[wine] %s: %s in %s (%s profile), log %s", profile.id.c_str(), launch.program.c_str(),
                  launch.prefix.c_str(), launch.custom_profile ? "own" : "generated", log_path.c_str());
    if (launch.setup)
        platform::log("[wine] %s", launch.setup_note.c_str());
    if (wine_log)
        std::fprintf(wine_log, "akeno-wine prefix=%s sandbox=%d setup=%d\n%s\n", launch.prefix.c_str(),
                     launch.sandbox_prefix ? 1 : 0, launch.setup ? 1 : 0, launch.profile_text.c_str());
    const int stage = akeno_wine_run(&config);
    // Only a start that failed comes back.
    error = "Wine konnte nicht gestartet werden (Schritt " + std::to_string(-stage) + "). Protokoll: " + log_path;
    if (wine_log)
        std::fclose(wine_log);
    wine_log = nullptr;
    return -1;
#endif
}

} // namespace akeno::play
#endif
