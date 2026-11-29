// Akeno Gaming Hub - play mode dispatch.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/play.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/heartbeat.hpp"
#include "play/library.hpp"

#include <cstdlib>
#include <cstring>

namespace akeno::play
{

// Implemented in easyrpg.cpp when the EasyRPG runtime is compiled in.
int run_easyrpg(const GameProfile &profile, std::string &error);
// Implemented in windows_backend.cpp when the Windows runtime is compiled in.
int run_windows(const GameProfile &profile, std::string &error);
// Implemented in linux_backend.cpp when the Linux runtime is compiled in.
int run_linux(const GameProfile &profile, std::string &error);
// Implemented in mkxpz_backend.cpp when the RPG Maker XP/VX/VX Ace runtime is compiled in.
int run_mkxpz(const GameProfile &profile, std::string &error);
// Implemented in java_backend.cpp when the Java runtime is compiled in.
int run_java(const GameProfile &profile, std::string &error);
// --- html5 --- Implemented in html5/html5_backend.cpp when the HTML5 runtime is compiled in.
int run_html5(const GameProfile &profile, std::string &error);
// --- end html5 ---
// --- LÖVE / Ren'Py: love_backend.cpp, renpy_backend.cpp (AKENO_WITH_LOVE / AKENO_WITH_RENPY) ---
int run_love(const GameProfile &profile, std::string &error);
int run_renpy(const GameProfile &profile, std::string &error);
// --- end LÖVE / Ren'Py ---

bool runtime_built(const std::string &runtime)
{
#ifdef AKENO_WITH_EASYRPG
    if (runtime == "easyrpg")
        return true;
#endif
#ifdef AKENO_WITH_WINE
    if (runtime == "windows")
        return true;
#endif
#ifdef AKENO_WITH_MKXPZ
    if (runtime == "mkxpz")
        return true;
#endif
#ifdef AKENO_WITH_LINUX
    if (runtime == "linux")
        return true;
#endif
#ifdef AKENO_WITH_JAVA
    if (runtime == "java")
        return true;
#endif
    // --- html5 ---
#ifdef AKENO_WITH_HTML5
    if (runtime == "html5")
        return true;
#endif
    // --- end html5 ---
    // --- LÖVE / Ren'Py ---
#ifdef AKENO_WITH_LOVE
    if (runtime == "love")
        return true;
#endif
#if defined(AKENO_WITH_RENPY) || defined(AKENO_WITH_RENPY7) // Ren'Py 8 and/or Ren'Py 7
    if (runtime == "renpy")
        return true;
#endif
    // --- end LÖVE / Ren'Py ---
    (void)runtime;
    return false;
}

int run(const std::string &id, std::string &error)
{
    auto profile = read_profile(id);
    if (!profile)
    {
        error = "Kein Startprofil für " + id;
        return -1;
    }
    if (!fs::is_dir(profile->folder))
    {
        error = "Die Spieldateien fehlen: " + profile->folder;
        return -1;
    }
    // --- guard: runtime switch (Runtimes tab, runtimes.json) and the crash/boot guard (play/guard.hpp) ---
    if (runtime_built(profile->runtime) && !guard::runtime_enabled(profile->runtime))
    {
        error = "Die Akeno-Runtime \"" + profile->runtime +
                "\" ist ausgeschaltet (Runtimes). Nach wiederholten Abstürzen schaltet Akeno sie selbst aus.";
        return -1;
    }
    // A session marker while the runtime runs; leaving run() (any return below) removes it.
    struct Session
    {
        bool active;
        ~Session()
        {
            if (active)
                guard::mark_clean_exit();
        }
    } session{runtime_built(profile->runtime)};
    if (session.active)
        guard::mark_play_start(profile->runtime, profile->id);
    // --- end guard ---
    fs::make_dirs(profile->saves);
    profile->last_played = platform::unix_time();
    write_profile(*profile);
    platform::log("[play] %s (%s) with runtime %s from %s", profile->title.c_str(), profile->id.c_str(),
                  profile->runtime.c_str(), profile->folder.c_str());
    // --- stability: a PS5 title has no environment; libraries that build paths from $HOME get the
    // game's save folder instead of a null pointer (EasyRPG crashed on getenv("HOME"), 29.11.2026) ---
    if (platform::is_console() && !std::getenv("HOME"))
        ::setenv("HOME", profile->saves.c_str(), 0);
    // --- end stability ---
    const Heartbeat heartbeat(profile->runtime); // [play] heartbeat lines: frames reaching the screen
#ifdef AKENO_WITH_EASYRPG
    if (profile->runtime == "easyrpg")
        return run_easyrpg(*profile, error);
#endif
#ifdef AKENO_WITH_WINE
    if (profile->runtime == "windows")
        return run_windows(*profile, error);
#endif
#ifdef AKENO_WITH_MKXPZ
    if (profile->runtime == "mkxpz")
        return run_mkxpz(*profile, error);
#endif
#ifdef AKENO_WITH_LINUX
    if (profile->runtime == "linux")
        return run_linux(*profile, error);
#endif
#ifdef AKENO_WITH_JAVA
    if (profile->runtime == "java")
        return run_java(*profile, error);
#endif
    // --- html5 ---
#ifdef AKENO_WITH_HTML5
    if (profile->runtime == "html5")
        return run_html5(*profile, error);
#endif
    // --- end html5 ---
    // --- LÖVE / Ren'Py ---
#ifdef AKENO_WITH_LOVE
    if (profile->runtime == "love")
        return run_love(*profile, error);
#endif
#if defined(AKENO_WITH_RENPY) || defined(AKENO_WITH_RENPY7) // Ren'Py 8 and/or Ren'Py 7
    if (profile->runtime == "renpy")
        return run_renpy(*profile, error);
#endif
    // --- end LÖVE / Ren'Py ---
    error = "Die Akeno-Runtime \"" + profile->runtime + "\" ist in diesem Build nicht enthalten";
    return -1;
}

} // namespace akeno::play
