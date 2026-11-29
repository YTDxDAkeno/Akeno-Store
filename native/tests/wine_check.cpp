// Akeno Gaming Hub - Akeno's Wine launch read back by Prospero Win's own code (v0.3.0).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// `make -C native wine-check` compiles Prospero Win's portable profile parser and argument
// splitter from the pinned release sources (tools/wine.sh) and checks that the profile Akeno
// generates is accepted and means what Akeno intends: the console reads it with that parser.
#include "play/wine_launch.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "pw_game_profile.h"
#include "pw_wine_launch.h"
}

using namespace akeno;

static int checks = 0, failures = 0;
#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                         \
        }                                                                                                              \
    } while (0)

static bool parse(const std::string &text, PwGameProfile &out)
{
    return pw_game_profile_parse(reinterpret_cast<const std::uint8_t *>(text.data()), text.size(), &out) == PW_OK;
}

int main()
{
    GameProfile profile;
    profile.id = "itch-maker-hollow-game";
    profile.title = "Hollow Game: Pokémon-Edition";
    profile.arguments = "-screen-fullscreen 1 \"-name=Ash Ketchum\"";
    const std::string exe = play::wine_dos_path("/data/akeno/library/itch-maker-hollow-game/game/Hollow Game.exe");
    const std::string dir = play::wine_dos_path("/data/akeno/library/itch-maker-hollow-game/game");
    PwGameProfile game;
    CHECK(parse(play::wine_profile_text(profile, exe, dir, true), game));
    CHECK(exe == game.app.executable && dir == game.app.working_directory);
    CHECK(std::strcmp(game.app.id, "itch-maker-hollow-game") == 0 &&
          std::strcmp(game.app.name, "Hollow Game: Pokémon-Edition") == 0);
    CHECK(game.app.architecture == PW_APP_ARCH_PE64 && game.app.graphics == PW_APP_GRAPHICS_AUTO);
    CHECK(game.display.width == 1920 && game.display.height == 1080 &&
          game.display.scaling == PW_GAME_SCALING_FIT && !game.display.show_fps && !game.display.menu);
    CHECK(game.input.mode == PW_GAME_INPUT_XINPUT);
    CHECK(std::strcmp(game.app.arguments, profile.arguments.c_str()) == 0);
    // Prospero Win splits the arguments the way Akeno validated them.
    char storage[PW_APP_ARGUMENTS_CAPACITY];
    const char *words[PW_WINE_LAUNCH_WORDS];
    const int count = pw_wine_launch_split(game.app.arguments, storage, sizeof storage, words, PW_WINE_LAUNCH_WORDS);
    std::vector<std::string> ours;
    CHECK(play::split_wine_arguments(profile.arguments, ours) && count == static_cast<int>(ours.size()));
    for (int i = 0; i < count && i < static_cast<int>(ours.size()); ++i)
        CHECK(ours[static_cast<std::size_t>(i)] == words[i]);
    // A 32-bit program, no arguments, a name that needed cleaning, the longest path Akeno allows.
    profile.arguments.clear();
    profile.title = "; [Revolution]\nOnline";
    CHECK(parse(play::wine_profile_text(profile, exe, dir, false), game));
    CHECK(game.app.architecture == PW_APP_ARCH_PE32 && game.app.arguments[0] == 0 &&
          std::strcmp(game.app.name, "Revolution] Online") == 0);
    const std::string longest = "Z:\\" + std::string(252, 'a') + ".exe";
    CHECK(longest.size() == 259 && play::wine_dos_path("/" + std::string(252, 'a') + ".exe") == longest);
    CHECK(parse(play::wine_profile_text(profile, longest, dir, false), game));
    // What Prospero Win refuses, Akeno never writes: a path one character longer.
    CHECK(play::wine_dos_path("/" + std::string(253, 'a') + ".exe").empty());
    CHECK(!parse(play::wine_profile_text(profile, "Z:\\" + std::string(253, 'a') + ".exe", dir, false), game));
    // wine.json settings: what the parser makes of them.
    wine::GameSettings settings;
    std::string settings_error;
    CHECK(wine::parse_game_settings("{\"schema\":1,\"dll_overrides\":\"d3d9=n,b;dinput8=b\",\"resolution\":\"1280x720\","
                                    "\"graphics\":\"opengl\",\"view\":\"desktop\"}",
                                    settings, settings_error));
    CHECK(parse(play::wine_profile_text(profile, exe, dir, true, settings, "-windowed -lang de"), game));
    CHECK(std::strcmp(game.app.dll_overrides, "d3d9=n,b;dinput8=b") == 0 && game.app.graphics == PW_APP_GRAPHICS_ZINK);
    CHECK(game.display.width == 1280 && game.display.height == 720 && game.display.view == PW_GAME_VIEW_DESKTOP);
    CHECK(std::strcmp(game.app.arguments, "-windowed -lang de") == 0);
    settings.input = "keyboard";
    settings.input_preset = "dinput-pad";
    CHECK(parse(play::wine_profile_text(profile, exe, dir, true, settings, ""), game));
    CHECK(game.input.mode == PW_GAME_INPUT_KEYBOARD && std::strcmp(game.input.preset, "dinput-pad") == 0);
    for (const char *graphics : {"dxvk", "gdi"})
    {
        settings.graphics = graphics;
        CHECK(parse(play::wine_profile_text(profile, exe, dir, true, settings, ""), game));
    }
    // A silent installer launch: msiexec from system32 is a valid executable for the parser.
    CHECK(parse(play::wine_profile_text(profile, "C:\\windows\\system32\\msiexec.exe", "C:\\windows\\system32", true,
                                        wine::GameSettings{}, "/i \"Z:\\data\\akeno\\runtimes\\wine-deps\\m.msi\" /qn"),
                game));
    std::printf("%d checks, %d failures (Prospero Win v0.3.0 parser)\n", checks, failures);
    return failures ? 1 : 0;
}
