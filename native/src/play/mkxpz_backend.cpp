// Akeno Gaming Hub - play mode side of the RPG Maker XP / VX / VX Ace runtime (mkxp-z, GPL-2.0+).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// mkxp-z reads mkxp.json from its working directory. Akeno runs it in the game's config folder
// (<library>/<id>/config) with an mkxp.json of its own: the game's mkxp.json when it ships one
// (Pokémon Essentials fan games do), plus the game folder, the player's own RTP copies, the RGSS
// compatibility script and the window settings. The game folder itself is never written to. The
// RTP is never bundled.
//
// Host (MKXPZ=1): the pinned mkxp-z binary from tools/mkxpz.sh host in its own process (test path).
// PS5 (AKENO_MKXPZ=1, with AKENO_GL=1): mkxp-z is linked into the eboot as one object
// (tools/mkxpz.sh ps5, play/mkxpz/akeno_mkxpz.h) and runs in this process; every start-up stage
// goes to akeno.log, errors come back here and play mode returns to the hub with them.
#ifdef AKENO_WITH_MKXPZ
#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/library.hpp"

#include "yyjson.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#ifdef AKENO_HOST
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#else
#define AKENO_MKXPZ_LINKED 1
#include "play/host/akeno_host.h"
#include "play/host/host_core.hpp"
#include "play/mkxpz/akeno_mkxpz.h"

#include <SDL.h>
#include <cerrno>
#include <cstdio>
#include <mutex>
#include <sys/stat.h>
#endif

#ifndef AKENO_ASSET_DIR
#define AKENO_ASSET_DIR "assets"
#endif

namespace akeno::play
{
namespace
{

// RTP folder name for the game's RGSS version: xp, vx or vxace (<data>/rtp/<name>/).
std::string rtp_name(const std::string &game)
{
    const auto exists = [&](const char *name) { return fs::is_file(fs::join(game, name)); };
    if (exists("Game.rgss3a") || exists("Data/Scripts.rvdata2"))
        return "vxace";
    if (exists("Game.rgss2a") || exists("Data/Scripts.rvdata"))
        return "vx";
    return "xp";
}

// The game's mkxp.json (comments and trailing commas allowed, as mkxp-z accepts) with Akeno's keys.
std::string make_config(const GameProfile &profile, const std::string &rtp, const std::string &compat,
                        const std::string &rubylib)
{
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = nullptr;
    if (const auto text = fs::read_file(fs::join(profile.folder, "mkxp.json"), 1024 * 1024))
    {
        yyjson_doc *own = yyjson_read(text->data(), text->size(),
                                      YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS);
        if (own && yyjson_is_obj(yyjson_doc_get_root(own)))
            root = yyjson_val_mut_copy(doc, yyjson_doc_get_root(own));
        yyjson_doc_free(own);
    }
    if (!root)
        root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    const auto set = [&](const char *key, yyjson_mut_val *value) {
        yyjson_mut_obj_remove_key(root, key);
        yyjson_mut_obj_add_val(doc, root, key, value);
    };
    set("gameFolder", yyjson_mut_strcpy(doc, profile.folder.c_str()));
    set("fullscreen", yyjson_mut_bool(doc, platform::is_console()));
    if (platform::is_console())
        set("winResizable", yyjson_mut_false(doc)); // ps5gl: one fixed 1920x1080 window
    yyjson_mut_val *rtps = yyjson_mut_arr(doc);
    if (fs::is_dir(rtp))
        yyjson_mut_arr_add_strcpy(doc, rtps, rtp.c_str());
    set("RTP", rtps);
    // tsukuru-player's RGSS compatibility script first, then the game's own preload scripts.
    yyjson_mut_val *preload = yyjson_mut_arr(doc);
    if (!compat.empty())
        yyjson_mut_arr_add_strcpy(doc, preload, compat.c_str());
    if (yyjson_mut_val *own = yyjson_mut_obj_get(root, "preloadScript"))
    {
        if (yyjson_mut_is_str(own))
            yyjson_mut_arr_add_strcpy(doc, preload, yyjson_mut_get_str(own));
        else if (yyjson_mut_is_arr(own))
        {
            size_t index, count;
            yyjson_mut_val *item;
            yyjson_mut_arr_foreach(own, index, count, item) if (yyjson_mut_is_str(item))
                yyjson_mut_arr_add_strcpy(doc, preload, yyjson_mut_get_str(item));
        }
    }
    set("preloadScript", preload);
    // The .rb parts of Ruby's standard library (console: assets/mkxpz/ruby). With rubyLoadpath set,
    // mkxp-z no longer adds the game folder itself, so it comes first.
    if (!rubylib.empty())
    {
        yyjson_mut_val *paths = yyjson_mut_arr(doc);
        yyjson_mut_arr_add_strcpy(doc, paths, profile.folder.c_str());
        if (yyjson_mut_val *own = yyjson_mut_obj_get(root, "rubyLoadpath"))
        {
            if (yyjson_mut_is_str(own))
                yyjson_mut_arr_add_strcpy(doc, paths, yyjson_mut_get_str(own));
            else if (yyjson_mut_is_arr(own))
            {
                size_t index, count;
                yyjson_mut_val *item;
                yyjson_mut_arr_foreach(own, index, count, item) if (yyjson_mut_is_str(item))
                    yyjson_mut_arr_add_strcpy(doc, paths, yyjson_mut_get_str(item));
            }
        }
        yyjson_mut_arr_add_strcpy(doc, paths, rubylib.c_str());
        set("rubyLoadpath", paths);
    }
    char *json = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, nullptr);
    std::string out = json ? json : "{}";
    std::free(json);
    yyjson_mut_doc_free(doc);
    return out;
}

#ifdef AKENO_MKXPZ_LINKED
// What the embedded mkxp-z reports back (any thread).
struct Embedded
{
    std::mutex lock;
    std::string stage, error, saves;
};
Embedded embedded;
#endif

} // namespace

int run_mkxpz(const GameProfile &profile, std::string &error)
{
    const std::string config = fs::join(library_dir(profile.id), "config");
    fs::make_dirs(config);
    const std::string rtp = fs::join(fs::join(platform::data_dir(), "rtp"), rtp_name(profile.folder));
    std::string compat = fs::join(AKENO_ASSET_DIR, "mkxpz/rgss_compat.rb");
    if (!fs::is_file(compat))
        compat.clear();
    std::string rubylib = fs::join(AKENO_ASSET_DIR, "mkxpz/ruby"); // console only (ps5/build.sh)
    if (!fs::is_dir(rubylib))
        rubylib.clear();
    if (!fs::write_atomic(fs::join(config, "mkxp.json"), make_config(profile, rtp, compat, rubylib)))
    {
        error = "Die mkxp-z-Konfiguration ist nicht beschreibbar: " + config;
        return -1;
    }
    platform::log("[play] mkxp-z for %s (RTP %s%s, compatibility script %s)", profile.folder.c_str(), rtp.c_str(),
                  fs::is_dir(rtp) ? "" : ", not present", compat.empty() ? "missing" : compat.c_str());
#ifdef AKENO_HOST
    // Host test path: the pinned mkxp-z build from tools/mkxpz.sh in its own process.
    std::vector<char *> argv{const_cast<char *>(AKENO_MKXPZ_BIN), nullptr};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addchdir_np(&actions, config.c_str());
    // On Linux mkxp-z starts in $SRCDIR (else next to its binary) and reads mkxp.json there. HOME is
    // the saves folder, as on the console (the compatibility script keeps its TEMP folder there).
    // libruby.so of the build sits in ../lib (the build cache may have moved, so not only its rpath).
    const std::string bin = AKENO_MKXPZ_BIN;
    std::string libs = bin.substr(0, bin.rfind('/')) + "/../lib";
    if (const char *old = std::getenv("LD_LIBRARY_PATH"); old && *old)
        libs += std::string(":") + old;
    std::vector<std::string> variables{"SRCDIR=" + config, "HOME=" + profile.saves, "LD_LIBRARY_PATH=" + libs};
    for (char **variable = environ; *variable; ++variable)
        if (std::strncmp(*variable, "SRCDIR=", 7) != 0 && std::strncmp(*variable, "HOME=", 5) != 0 &&
            std::strncmp(*variable, "LD_LIBRARY_PATH=", 16) != 0)
            variables.emplace_back(*variable);
    std::vector<char *> envp;
    for (std::string &variable : variables)
        envp.push_back(variable.data());
    envp.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, AKENO_MKXPZ_BIN, &actions, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0)
    {
        error = "mkxp-z fehlt (native/tools/mkxpz.sh host): " AKENO_MKXPZ_BIN;
        return -1;
    }
    int status = 0;
    waitpid(pid, &status, 0);
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    platform::log("[play] mkxp-z ended with %d", code);
    if (code != 0)
        error = "mkxp-z wurde mit Code " + std::to_string(code) + " beendet (Konfiguration: " + config + ")";
    return code == 0 ? 0 : -1;
#else
    // Linked mkxp-z: stages and errors come back through akeno_mkxpz.h.
    {
        std::lock_guard<std::mutex> hold(embedded.lock);
        embedded.stage.clear();
        embedded.error.clear();
        embedded.saves = profile.saves;
    }
    platform::log("[mkxp-z] stage: Akeno session (mkxp-z %s)", akeno_mkxpz_version());
    const AkenoHostGame game{"mkxpz", profile.id.c_str(), profile.title.c_str(), profile.folder.c_str(),
                             profile.saves.c_str()};
    if (akeno_host_begin(&game) != 0)
    {
        error = akeno_host_error();
        return -1;
    }
    akeno_host_controller(); // the return combination reads the first pad
    // The compatibility script keeps a TEMP folder in $HOME: the saves folder, never the game folder.
    setenv("HOME", profile.saves.c_str(), 1);
    // ps5-opengl's SDL driver; mkxp-z starts video itself, on its RGSS thread (mkxp-z-akeno.patch).
    if (platform::is_console())
        SDL_SetHint(SDL_HINT_VIDEODRIVER, host::kGlVideoDriver);
    if (SDL_WasInit(SDL_INIT_VIDEO))
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    if (::chdir(config.c_str()) != 0)
    {
        akeno_host_end();
        error = "Kein Zugriff auf " + config;
        return -1;
    }
    platform::log("[mkxp-z] stage: akeno_mkxpz_main in %s", config.c_str());
    char name[] = "mkxp-z";
    char *argv[] = {name, nullptr};
    const int code = akeno_mkxpz_main(1, argv);
    akeno_host_end();
    std::string stage, failure;
    {
        std::lock_guard<std::mutex> hold(embedded.lock);
        stage = embedded.stage;
        failure = embedded.error;
    }
    platform::log("[play] mkxp-z ended with %d (last stage: %s)%s%s", code, stage.c_str(), failure.empty() ? "" : ": ",
                  failure.c_str());
    if (!failure.empty())
    {
        error = "mkxp-z: " + failure + " (Schritt: " + stage + ")";
        return -1;
    }
    return 0;
#endif
}

} // namespace akeno::play

#ifdef AKENO_MKXPZ_LINKED
// ---- what the linked mkxp-z imports (play/mkxpz/akeno_mkxpz.h) ----
using akeno::play::embedded;

extern "C" {

void akeno_mkxpz_log(const char *line) { akeno::platform::log("[mkxp-z] %s", line ? line : ""); }

void akeno_mkxpz_stage(const char *stage)
{
    {
        std::lock_guard<std::mutex> hold(embedded.lock);
        embedded.stage = stage ? stage : "";
    }
    akeno::platform::log("[mkxp-z] stage: %s", stage ? stage : "");
}

void akeno_mkxpz_error(const char *message)
{
    {
        std::lock_guard<std::mutex> hold(embedded.lock);
        if (embedded.error.empty())
            embedded.error = message ? message : "";
    }
    akeno::platform::log("[mkxp-z] error: %s", message ? message : "");
}

void akeno_mkxpz_message(const char *text) { akeno::platform::log("[mkxp-z] message box: %s", text ? text : ""); }

int akeno_mkxpz_should_quit(void) { return akeno_host_should_return(); }

const char *akeno_mkxpz_saves_dir(void)
{
    // Set before akeno_mkxpz_main and not changed while it runs.
    return embedded.saves.c_str();
}

// mkxp-z or Ruby ending the process (Kernel#exit!, a fatal error): back to the hub instead.
void akeno_mkxpz_exit(int code)
{
    akeno::platform::log("[mkxp-z] exit(%d) called: back to the hub", code);
    akeno_host_return_to_hub(code == 0 ? 0 : -1);
}

void akeno_mkxpz_abort(void)
{
    akeno::platform::log("[mkxp-z] abort() called (last stage: %s): back to the hub", embedded.stage.c_str());
    akeno_host_return_to_hub(-1);
}

} // extern "C"
#endif
#endif
