// Akeno Gaming Hub - host tests for the Windows runtime's own parts: the prefix builder
// (wine_prefix.cpp), installer detection and per-game settings. No Wine is started here.
// With AKENO_WINE_RUNTIME=<folder with wine/lib/wine/...> (the real component, unpacked from
// Prospero Win's release ZIP) a complete prefix is built from Wine's real modules too.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/util.hpp"
#include "play/wine_prefix.hpp"
#include "play/wine_setup.hpp"
#include "stores/itch_store.hpp"
#include "play/library.hpp"
#include "play/wine_launch.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

using namespace akeno;
using akeno::itch::pick_upload;
using akeno::itch::Upload;

static int failures = 0, checks = 0;
#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        ++checks;                                                                                                      \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            ++failures;                                                                                                \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                  \
        }                                                                                                              \
    } while (0)

static std::string temp_dir(const char *name)
{
    const std::string dir = "/tmp/akeno-wine-tests-" + std::to_string(::getpid()) + "/" + name;
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    return dir;
}

static bool has(const std::string &text, const std::string &part) { return text.find(part) != std::string::npos; }

static void test_registry_format()
{
    wine::Registry reg;
    reg.make_link("Machine\\System\\CurrentControlSet", "\\Registry\\Machine\\System\\ControlSet001");
    wine::RegKey *env = reg.open("Machine\\System\\CurrentControlSet\\Control\\Session Manager\\Environment", true);
    CHECK(env && env->path() == "Machine\\System\\ControlSet001\\Control\\Session Manager\\Environment");
    reg.set_string(env, "PATH", "%SystemRoot%\\system32", wine::REG_EXPAND_SZ_T);
    reg.set_dword(env, "Count", 0x2a);
    reg.set_string(env, "Umlaut", "Größe \"x\"");
    const std::string text = reg.save("Machine");
    CHECK(starts_with(text, "WINE REGISTRY Version 2\n;; All keys relative to \\\\Machine\n\n#arch=win64\n"));
    CHECK(has(text, "[System\\\\ControlSet001\\\\Control\\\\Session Manager\\\\Environment] 1764000000\n"));
    CHECK(has(text, "\"PATH\"=str(2):\"%SystemRoot%\\\\system32\"\n"));
    CHECK(has(text, "\"Count\"=dword:0000002a\n"));
    CHECK(has(text, "\"Umlaut\"=\"Gr\\xf6\\x00dfe \\\"x\\\"\"\n"));
    // the link key: #link and the target as UTF-16 without terminator
    CHECK(has(text, "[System\\\\CurrentControlSet] 1764000000\n#time="));
    CHECK(has(text, "#link\n\"SymbolicLinkValue\"=hex(6):5c,00,52,00"));
    // keys sorted as Wine sorts them, case-insensitively
    wine::Registry sorted;
    sorted.open("Machine\\b", true);
    sorted.open("Machine\\A", true);
    const std::string order = sorted.save("Machine");
    CHECK(order.find("[A]") < order.find("[b]"));
    // round trip through the loader keeps values, links and escapes
    wine::Registry back;
    CHECK(back.load("Machine", text));
    CHECK(back.save("Machine") == text);
    wine::RegKey *again = back.open("Machine\\System\\CurrentControlSet\\Control\\Session Manager\\Environment", false);
    CHECK(again && again->value("umlaut") && wine::utf8_from_utf16le(again->value("umlaut")->data) == "Größe \"x\"");
}

static void test_wow64_redirection()
{
    wine::Registry reg;
    // what wine.inf [Wow64] makes, then a 32-bit write
    reg.make_link("Machine\\Software\\Wow6432Node\\Classes", "\\Registry\\Machine\\Software\\Classes\\Wow6432Node");
    reg.open("Machine\\Software\\Classes\\Wow6432Node\\CLSID", true)->parent->wowshare = true;
    reg.make_link("Machine\\Software\\Wow6432Node\\Microsoft\\OLE", "\\Registry\\Machine\\Software\\Microsoft\\OLE");
    CHECK(reg.open("Machine\\Software\\Classes\\CLSID\\{x}", true, true)->path() ==
          "Machine\\Software\\Classes\\Wow6432Node\\CLSID\\{x}");
    // a class key that only exists 64-bit is shared (KEY_WOWSHARE fallback)
    reg.open("Machine\\Software\\Classes\\.txt", true);
    CHECK(reg.open("Machine\\Software\\Classes\\.txt", true, true)->path() == "Machine\\Software\\Classes\\.txt");
    CHECK(reg.open("Machine\\Software\\Foo", true, true)->path() == "Machine\\Software\\Wow6432Node\\Foo");
    CHECK(reg.open("Machine\\Software\\Microsoft\\OLE", true, true)->path() == "Machine\\Software\\Microsoft\\OLE");
    CHECK(reg.open("Machine\\Software\\Foo", true, false)->path() == "Machine\\Software\\Foo");
}

static void test_inf()
{
    wine::Inf inf;
    std::string error;
    const std::string text = "[Version]\nsignature=\"$CHICAGO$\"\n[Strings]\nCV=\"Software\\Microsoft\"\n"
                             "[Install.ntamd64]\nNeeds=Base\nAddReg=\\\n  One,\\\n  Two\n"
                             "[Base]\nAddReg=Three\n"
                             "[One]\nHKLM,%CV%\\A,\"Name\",,\"%11%\\x.dll\" ; comment\n"
                             "HKLM,%CV%\\A,\"Num\",0x10001,0x20\nHKLM,%CV%\\A,\"Quote\",,\"say \"\"hi\"\"\"\n"
                             "HKLM,%CV%\\A,Keep,2,\"first\"\nHKLM,%CV%\\A,Keep,2,\"second\"\n"
                             "HKLM,%CV%\\A,\"Multi\",0x10000,\"a\",\"b\"\nHKLM,%CV%\\A,\"Bin\",1,01,ff\n"
                             "HKLM,%CV%\\A,\"Pct\",0x20000,\"%%ProgramFiles%%\"\nHKLM,%CV%\\A,\"Dw\",0x00040002,0x00278d00\n"
                             "[Two]\nHKCU,Software\\Wine,,16\n[Three]\nHKCR,.chm,,2,\"chm.file\"\n";
    CHECK(inf.parse(text, error));
    const auto *one = inf.section("one");
    CHECK(one && one->size() == 9);
    if (one && one->size() > 2)
    {
        CHECK((*one)[0].fields.size() == 5 && (*one)[2].fields[4] == "say \"hi\"");
        CHECK(inf.substitute((*one)[0].fields[1], [](int) { return std::string(); }) == "Software\\Microsoft\\A");
        CHECK(inf.substitute((*one)[0].fields[4], [](int id) { return id == 11 ? std::string("C:\\sys") : ""; }) ==
              "C:\\sys\\x.dll");
    }
    const auto *install = inf.section("Install.ntamd64");
    CHECK(install && install->size() == 2 && (*install)[1].key == "AddReg" && (*install)[1].fields.size() == 2);
    CHECK(inf.substitute("%%ProgramFiles%%", [](int) { return std::string(); }) == "%ProgramFiles%");
}

static void test_rgs()
{
    wine::Registry reg;
    std::string error;
    const std::string script = "HKCR\n{\n    NoRemove CLSID\n    {\n        '{11111111-2222-3333-4444-555555555555}' = s "
                               "'Thing''s name'\n        {\n            InprocServer32 = s '%MODULE%'\n            {\n"
                               "                val ThreadingModel = s 'Both'\n            }\n"
                               "            val Flags = d '17'\n            val Raw = b '0aFF'\n        }\n    }\n}\n";
    CHECK(wine::run_rgs(reg, script, {{"MODULE", "C:\\windows\\system32\\x.dll"}}, false, error));
    wine::RegKey *key = reg.open("Machine\\Software\\Classes\\CLSID\\{11111111-2222-3333-4444-555555555555}", false);
    CHECK(key && key->value("") && wine::utf8_from_utf16le(key->value("")->data) == "Thing's name");
    CHECK(key && key->value("Flags") && key->value("Flags")->data == std::string("\x11\0\0\0", 4));
    CHECK(key && key->value("Raw") && key->value("Raw")->data == "\x0a\xff");
    wine::RegKey *server = reg.open(key ? key->path() + "\\InprocServer32" : "x", false);
    CHECK(server && wine::utf8_from_utf16le(server->value("")->data) == "C:\\windows\\system32\\x.dll");
    CHECK(server && server->value("ThreadingModel"));
    CHECK(!wine::run_rgs(reg, "HKCR { x = s '%UNKNOWN%' }", {}, false, error));
}

static void test_placeholder()
{
    for (const bool pe64 : {true, false})
    {
        const std::string dll = wine::placeholder_dll("dsound.dll", pe64);
        const wine::PeInfo pe = wine::read_pe(dll);
        CHECK(pe.valid && pe.pe64 == pe64 && pe.machine == (pe64 ? 0x8664 : 0x14c));
        // server/mapping.c reads the signature right after the 64-byte DOS header
        CHECK(dll.compare(0x40, 21, std::string("Wine placeholder DLL\0", 21)) == 0);
        CHECK(dll.size() % 512 == 0 && dll.size() < 4096);
    }
}

static void test_windows_version()
{
    const std::string dir = temp_dir("version");
    wine::Registry reg;
    reg.set_string(reg.open("User\\S-1-5-21-0-0-0-1000\\Environment", true), "TEMP", "x", wine::REG_EXPAND_SZ_T);
    CHECK(fs::write_atomic(fs::join(dir, "user.reg"), reg.save("User\\S-1-5-21-0-0-0-1000")));
    std::string error;
    CHECK(wine::set_app_windows_version(dir, "Game.exe", "win7", error));
    const std::string text = fs::read_file(fs::join(dir, "user.reg")).value_or("");
    CHECK(has(text, "[Software\\\\Wine\\\\AppDefaults\\\\Game.exe]") && has(text, "\"Version\"=\"win7\""));
    CHECK(has(text, "\"TEMP\"=str(2):\"x\""));
    CHECK(wine::set_app_windows_version(dir, "Game.exe", "", error));
    CHECK(!has(fs::read_file(fs::join(dir, "user.reg")).value_or(""), "\"Version\""));
    CHECK(!wine::set_app_windows_version(dir, "Game.exe", "win3.1", error));
}

// A small fake runtime: two PE modules with a WINE_REGISTRY script are enough to drive the
// whole builder (the real one is tested below when AKENO_WINE_RUNTIME is set).
static void test_build_small()
{
    const std::string root = temp_dir("small");
    const std::string runtime = fs::join(root, "runtime");
    fs::make_dirs(fs::join(runtime, "wine/lib/wine/x86_64-windows"));
    fs::make_dirs(fs::join(runtime, "wine/lib/wine/i386-windows"));
    fs::write_atomic(fs::join(runtime, "wine/lib/wine/x86_64-windows/kernel32.dll"), wine::placeholder_dll("kernel32.dll", true));
    fs::write_atomic(fs::join(runtime, "wine/lib/wine/x86_64-windows/wowprospero.dll"), "MZ-not-really");
    fs::write_atomic(fs::join(runtime, "wine/lib/wine/i386-windows/kernel32.dll"), wine::placeholder_dll("kernel32.dll", false));
    fs::write_atomic(fs::join(runtime, "wine/lib/wine/i386-windows/krnl386.exe16"), "16-bit");
    wine::PrefixOptions options;
    options.runtime = runtime;
    options.inf = AKENO_ASSETS "/wine/wine.inf";
    options.prefix = fs::join(root, "prefix");
    wine::PrefixReport report;
    std::string error;
    CHECK(wine::build_prefix(options, {}, error, &report));
    if (!error.empty())
        std::fprintf(stderr, "build_prefix: %s\n", error.c_str());
    CHECK(fs::is_file(fs::join(options.prefix, "system.reg")) && fs::is_file(fs::join(options.prefix, "user.reg")));
    CHECK(fs::is_file(fs::join(options.prefix, "drive_c/windows/system32/kernel32.dll")));
    CHECK(fs::is_file(fs::join(options.prefix, "drive_c/windows/syswow64/kernel32.dll")));
    CHECK(!fs::exists(fs::join(options.prefix, "drive_c/windows/syswow64/krnl386.exe16")));
    CHECK(fs::is_dir(fs::join(options.prefix, "drive_c/users/prospero/AppData/Roaming")));
    CHECK(fs::read_file(fs::join(options.prefix, ".update-timestamp")).value_or("") == "disable\n");
    CHECK(!fs::exists(options.prefix + ".akeno-new"));
    const std::string system = fs::read_file(fs::join(options.prefix, "system.reg")).value_or("");
    CHECK(has(system, "[Software\\\\Microsoft\\\\Wow64\\\\x86]") && has(system, "@=\"wowprospero.dll\""));
    CHECK(!has(system, "@=\"wow64cpu.dll\""));
    CHECK(has(system, "[System\\\\ControlSet001\\\\Control\\\\Session Manager\\\\Environment]"));
    CHECK(has(system, "\"ComSpec\"=str(2):\"%SystemRoot%\\\\system32\\\\cmd.exe\""));
    CHECK(has(system, "\"ProgramFilesDir\"=\"C:\\\\Program Files\""));
    // the 32-bit view of the same key (Wow64Install)
    CHECK(has(system, "[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows\\\\CurrentVersion]"));
    CHECK(has(system, "\"ProgramFilesDir\"=\"C:\\\\Program Files (x86)\""));
    CHECK(has(system, "[System\\\\ControlSet001\\\\Services\\\\MountMgr]"));
    CHECK(has(system, "\"ProfileImagePath\"=\"C:\\\\users\\\\prospero\""));
    const std::string user = fs::read_file(fs::join(options.prefix, "user.reg")).value_or("");
    CHECK(has(user, "[Volatile Environment]") && has(user, "\"USERPROFILE\"=\"C:\\\\users\\\\prospero\""));
    CHECK(report.registry_errors == 0);
    for (const std::string &note : report.notes)
        std::fprintf(stderr, "  note: %s\n", note.c_str());
    // Not twice into an existing prefix.
    CHECK(!wine::build_prefix(options, {}, error, nullptr));
}

static void test_build_real()
{
    const char *runtime = std::getenv("AKENO_WINE_RUNTIME");
    if (!runtime || !*runtime)
    {
        std::printf("  (AKENO_WINE_RUNTIME not set: prefix from the real Wine modules skipped)\n");
        return;
    }
    for (const bool placeholders : {false, true})
    {
        const std::string root = temp_dir(placeholders ? "real-placeholders" : "real-copies");
        wine::PrefixOptions options;
        options.runtime = runtime;
        options.inf = AKENO_ASSETS "/wine/wine.inf";
        options.prefix = fs::join(root, "prefix");
        options.placeholders = placeholders;
        wine::PrefixReport report;
        std::string error;
        const auto start = std::chrono::steady_clock::now();
        CHECK(wine::build_prefix(options, {}, error, &report));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("  real runtime (%s): %zu modules, %zu registered, %zu manifests, %zu keys, %s, %.1f s, %zu notes\n",
                    placeholders ? "placeholders" : "copies", report.modules, report.registered, report.manifests,
                    report.keys, format_bytes(report.bytes).c_str(), seconds, report.notes.size());
        for (const std::string &note : report.notes)
            std::printf("    note: %s\n", note.c_str());
        if (!error.empty())
            std::printf("    error: %s\n", error.c_str());
        CHECK(report.registered > 50 && report.manifests > 3);
        const std::string system = fs::read_file(fs::join(options.prefix, "system.reg"), 256u << 20).value_or("");
        // COM classes the audio and input paths need (dsound, mmdevapi, dinput8, xaudio2_7)
        CHECK(has(system, "[Software\\\\Classes\\\\CLSID\\\\{BCDE0395-E52F-467C-8E3D-C4579291692E}"));
        CHECK(has(system, "[Software\\\\Classes\\\\CLSID\\\\{47D4D946-62E8-11CF-93BC-444553540000}"));
        CHECK(has(system, "[Software\\\\Classes\\\\Wow6432Node\\\\CLSID\\\\{47D4D946-62E8-11CF-93BC-444553540000}"));
        CHECK(has(system, "C:\\\\windows\\\\syswow64\\\\dsound.dll"));
        CHECK(fs::is_file(fs::join(options.prefix, "drive_c/windows/system32/wowprospero.dll")));
        bool comctl = false;
        for (const fs::Entry &e : fs::list(fs::join(options.prefix, "drive_c/windows/winsxs")))
            if (has(e.name, "microsoft.windows.common-controls") && has(e.name, "6.0"))
                comctl = true;
        CHECK(comctl);
        const std::string keep = std::getenv("AKENO_WINE_KEEP") ? std::getenv("AKENO_WINE_KEEP") : "";
        if (!keep.empty() && !placeholders)
        {
            fs::remove_tree(keep);
            fs::rename(options.prefix, keep);
        }
    }
}

static void test_setup_detection()
{
    const std::string dir = temp_dir("setup");
    // NSIS: the "NullsoftInst" first-header signature
    std::string nsis = wine::placeholder_dll("setup.exe", false);
    nsis += std::string(16, '\0') + "\xEF\xBE\xAD\xDE" "NullsoftInst" + std::string(64, '\0');
    fs::write_atomic(fs::join(dir, "nsis-setup.exe"), nsis);
    std::string inno = wine::placeholder_dll("setup.exe", false) + "Inno Setup Setup Data (6.2.0)" + std::string(32, '\0');
    fs::write_atomic(fs::join(dir, "inno-setup.exe"), inno);
    fs::write_atomic(fs::join(dir, "game.exe"), wine::placeholder_dll("game.exe", true));
    fs::write_atomic(fs::join(dir, "data.msi"), std::string("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8) + std::string(512, '\0'));
    CHECK(wine::detect_setup(fs::join(dir, "nsis-setup.exe")).kind == wine::SetupKind::Nsis);
    CHECK(wine::detect_setup(fs::join(dir, "inno-setup.exe")).kind == wine::SetupKind::Inno);
    CHECK(wine::detect_setup(fs::join(dir, "game.exe")).kind == wine::SetupKind::None);
    CHECK(wine::detect_setup(fs::join(dir, "data.msi")).kind == wine::SetupKind::Msi);
    const wine::SetupInfo n = wine::detect_setup(fs::join(dir, "nsis-setup.exe"));
    CHECK(n.runs_in_process && has(n.arguments, "/S") && has(n.arguments, "/D=C:\\Games\\"));
    const wine::SetupInfo i = wine::detect_setup(fs::join(dir, "inno-setup.exe"));
    CHECK(!i.runs_in_process && has(i.arguments, "/VERYSILENT"));
    CHECK(wine::looks_like_setup_name("Setup.exe") && wine::looks_like_setup_name("mygame-installer.exe") &&
          !wine::looks_like_setup_name("Game.exe"));
}

static void test_settings()
{
    wine::GameSettings s;
    std::string error;
    CHECK(wine::parse_game_settings("{\"schema\":1,\"prefix\":\"own\",\"windows_version\":\"win7\","
                                    "\"dll_overrides\":\"d3d9=n,b;dinput8=b\",\"resolution\":\"1280x720\","
                                    "\"arguments\":\"-windowed\",\"dependencies\":[\"mono\"],"
                                    "\"graphics\":\"opengl\",\"view\":\"window\"}",
                                    s, error));
    CHECK(s.own_prefix && s.windows_version == "win7" && s.dll_overrides == "d3d9=n,b;dinput8=b");
    CHECK(s.width == 1280 && s.height == 720 && s.arguments == "-windowed" && s.graphics == "opengl");
    CHECK(s.dependencies.size() == 1 && s.dependencies[0] == "mono");
    CHECK(!wine::parse_game_settings("{\"schema\":1,\"dll_overrides\":\"x\\\"; rm\"}", s, error));
    CHECK(!wine::parse_game_settings("{\"schema\":1,\"resolution\":\"99999x1\"}", s, error));
    CHECK(!wine::parse_game_settings("{\"schema\":1,\"windows_version\":\"dos\"}", s, error));
    CHECK(!wine::parse_game_settings("{\"schema\":1,\"dependencies\":[\"vcrun2019\"]}", s, error));
    wine::GameSettings back;
    CHECK(wine::parse_game_settings(wine::game_settings_json(s), back, error) && back.windows_version == "win7" &&
          back.width == 1280);
    const wine::Dependency *mono = wine::dependency("mono");
    CHECK(mono && has(mono->url, "wine-mono-11.3.0-x86.msi") && std::string(mono->sha256).size() == 64);
    CHECK(wine::dependency("gecko-x86_64") && !wine::dependency("vcrun2019"));
}

static void test_itch_exe_uploads()
{
    Upload setup;
    setup.id = 1;
    setup.filename = "MyGame-Setup.exe";
    setup.type = "default";
    setup.size = 100;
    setup.platforms.windows = true;
    Upload zip = setup;
    zip.id = 2;
    zip.filename = "MyGame.zip";
    zip.size = 50;
    std::string reason;
    const std::vector<Upload> both{setup, zip};
    const Upload *pick = pick_upload(both, "windows", reason);
    CHECK(pick && pick->id == 2); // the ZIP wins over a larger installer
    const std::vector<Upload> only{setup};
    pick = pick_upload(only, "windows", reason);
    CHECK(pick && pick->id == 1);
    CHECK(pick_upload(only, "", reason) != nullptr);
    CHECK(!pick_upload(only, "easyrpg", reason));
    Upload mac = setup;
    mac.platforms = {};
    mac.platforms.osx = true;
    CHECK(!pick_upload({mac}, "windows", reason)); // an .exe not tagged for Windows is not taken
}

// A library game that is only an NSIS installer: the launch becomes a silent installation
// into <game>/_installed; once a program is there, the next launch takes it.
static void test_setup_launch()
{
    const std::string data = temp_dir("data");
    ::setenv("AKENO_DATA_DIR", data.c_str(), 1);
    GameProfile profile;
    profile.id = "itch-setup-game";
    profile.title = "Setup Game";
    profile.runtime = "windows";
    profile.folder = fs::join(library_dir(profile.id), "game");
    profile.saves = fs::join(library_dir(profile.id), "saves");
    fs::make_dirs(profile.folder);
    std::string nsis = wine::placeholder_dll("setup.exe", false);
    nsis += std::string(16, '\0') + "\xEF\xBE\xAD\xDE" "NullsoftInst" + std::string(64, '\0');
    fs::write_atomic(fs::join(profile.folder, "SetupGame-Setup.exe"), nsis);
    CHECK(write_profile(profile));
    play::WineLaunch launch;
    std::string error;
    CHECK(play::prepare_wine_launch(profile, launch, error, false));
    if (!error.empty())
        std::fprintf(stderr, "setup launch: %s\n", error.c_str());
    CHECK(launch.setup && has(launch.program, "SetupGame-Setup.exe"));
    CHECK(launch.arguments.size() == 2 && launch.arguments[0] == "/S" &&
          launch.arguments[1] == "/D=" + play::wine_dos_path(fs::join(profile.folder, "_installed")));
    CHECK(has(launch.profile_text, "arguments = /S /D=Z:\\"));
    // the installer has run: a program in _installed is taken and remembered
    fs::make_dirs(fs::join(profile.folder, "_installed"));
    fs::write_atomic(fs::join(profile.folder, "_installed/SetupGame.exe"), wine::placeholder_dll("SetupGame.exe", true));
    play::WineLaunch game;
    CHECK(play::prepare_wine_launch(profile, game, error, false));
    CHECK(!game.setup && has(game.program, "_installed\\SetupGame.exe"));
    const auto saved = read_profile(profile.id);
    CHECK(saved && saved->program == "_installed/SetupGame.exe");
    // wine.json reaches the profile text; an invalid one stops the start with a German reason
    fs::write_atomic(fs::join(library_dir(profile.id), "wine.json"),
                     "{\"schema\":1,\"windows_version\":\"winxp\",\"resolution\":\"1280x720\",\"arguments\":\"-w\"}");
    CHECK(play::prepare_wine_launch(*saved, game, error, false) && has(game.profile_text, "desktop = 1280x720") &&
          has(game.profile_text, "arguments = -w"));
    fs::write_atomic(fs::join(library_dir(profile.id), "wine.json"), "{\"schema\":1,\"prefix\":\"elsewhere\"}");
    CHECK(!play::prepare_wine_launch(*saved, game, error, false) && has(error, "wine.json"));
    // An Inno Setup installer is refused with the reason (it needs a second process).
    fs::remove_tree(fs::join(library_dir(profile.id), "wine.json"));
    GameProfile inno = profile;
    inno.id = "itch-inno-game";
    inno.folder = fs::join(library_dir(inno.id), "game");
    fs::make_dirs(inno.folder);
    fs::write_atomic(fs::join(inno.folder, "setup.exe"),
                     wine::placeholder_dll("setup.exe", false) + "Inno Setup Setup Data (6.2.0)" + std::string(32, '\0'));
    CHECK(write_profile(inno));
    CHECK(!play::prepare_wine_launch(inno, game, error, false) && has(error, "zweiten Prozess"));
}

// AKENO_WINE_NET=1: Wine Mono from WineHQ or its maintainer's GitHub release, checked against
// the SHA-256 Wine pins (83 MB).
static void test_dependency_download()
{
    if (!std::getenv("AKENO_WINE_NET"))
        return;
    const std::string data = temp_dir("deps");
    ::setenv("AKENO_DATA_DIR", data.c_str(), 1);
    fs::make_dirs(fs::join(library_dir("mono-game"), ""));
    fs::write_atomic(fs::join(library_dir("mono-game"), "wine.json"), "{\"schema\":1,\"dependencies\":[\"mono\"]}");
    const auto missing = wine::missing_dependencies("mono-game");
    CHECK(missing.size() == 1);
    CHECK(wine::start_dependency_downloads(missing));
    CHECK(!wine::start_dependency_downloads(missing)); // one run at a time
    while (wine::dependency_downloads_running())
        ::usleep(200000);
    std::printf("  mono download: %s\n", wine::last_dependency_error().empty() ? "ok" : wine::last_dependency_error().c_str());
    CHECK(wine::missing_dependencies("mono-game").empty());
}

int main()
{
    test_dependency_download();
    test_itch_exe_uploads();
    test_setup_launch();
    test_registry_format();
    test_wow64_redirection();
    test_inf();
    test_rgs();
    test_placeholder();
    test_windows_version();
    test_build_small();
    test_build_real();
    test_setup_detection();
    test_settings();
    std::printf("wine tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
