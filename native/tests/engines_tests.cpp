// Akeno Gaming Hub - tests for LÖVE / Ren'Py / Godot / .NET detection (runtime/engines.cpp and its
// blocks in runtime/runtimes.cpp). Builds its fixtures itself in /tmp (no third-party game data).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "runtime/engines.hpp"
#include "runtime/runtimes.hpp"

#include "miniz.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <unistd.h>

using namespace akeno;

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

static const std::string kBase = "/tmp/akeno-engines-tests-" + std::to_string(::getpid());

static std::string make_dir(const std::string &name)
{
    const std::string dir = fs::join(kBase, name);
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    return dir;
}

static void put(const std::string &path, const std::string &data)
{
    fs::make_dirs(fs::parent(path));
    CHECK(fs::write_atomic(path, data));
}

static std::string zip_of(std::initializer_list<std::pair<const char *, std::string>> files)
{
    mz_zip_archive zip{};
    mz_zip_writer_init_heap(&zip, 0, 0);
    for (const auto &[name, data] : files)
        mz_zip_writer_add_mem(&zip, name, data.data(), data.size(), MZ_DEFAULT_COMPRESSION);
    void *buffer = nullptr;
    size_t size = 0;
    mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size);
    std::string out(static_cast<const char *>(buffer), size);
    mz_zip_writer_end(&zip);
    return out;
}

static std::string u32(std::uint32_t v)
{
    std::string s(4, '\0');
    for (int i = 0; i < 4; ++i)
        s[i] = static_cast<char>(v >> (8 * i));
    return s;
}

static std::string pck(std::uint32_t format, std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
{
    return "GDPC" + u32(format) + u32(major) + u32(minor) + u32(patch) + std::string(80, '\0');
}

static void love_tests()
{
    using engines::love_conf_version;
    CHECK(love_conf_version("function love.conf(t)\n  t.version = \"11.4\"\nend") == "11.4");
    CHECK(love_conf_version("function love.conf(c) c.version='0.10.2' end") == "0.10.2");
    CHECK(love_conf_version("-- t.version = \"0.9.0\"\nfunction love.conf(t) t.version = \"11.5\" end") == "11.5");
    CHECK(love_conf_version("--[[ t.version = \"0.9.0\" ]] function love.conf(t) end").empty());
    CHECK(love_conf_version("if t.version == \"11.0\" then end").empty());
    CHECK(love_conf_version("t.versionx = \"1\"").empty());
    CHECK(engines::love_major("11.5") == 11 && engines::love_major("0.10.2") == 10 &&
          engines::love_major("0.9.1") == 9 && engines::love_major("") == 0 && engines::love_major("12.0") == 12);

    const std::string conf = "function love.conf(t) t.version = \"11.4\" end\n";
    const std::string main = "function love.draw() love.graphics.print('hi') end\n";

    // Folder with main.lua, one level down as in download ZIPs.
    const std::string folder = make_dir("love-folder");
    put(fs::join(folder, "MyGame/main.lua"), main);
    put(fs::join(folder, "MyGame/conf.lua"), conf);
    Detection d = detect_game(folder);
    CHECK(d.engine == "love" && d.runtime == "love" && d.engine_version == "11.4" && d.engine_name == "LÖVE 11.4");
    CHECK(d.root == fs::join(folder, "MyGame") && d.program.empty());

    // main.lua without anything of LÖVE (Solar2D and others) is not taken.
    const std::string other = make_dir("lua-other");
    put(fs::join(other, "main.lua"), "local x = display.newRect(0, 0, 10, 10)\n");
    CHECK(detect_game(other).engine != "love");

    // .love archive.
    const std::string archive = make_dir("love-archive");
    const std::string love_file = fs::join(archive, "game.love");
    put(love_file, zip_of({{"main.lua", main}, {"conf.lua", "function love.conf(t) t.version = \"0.10.2\" end"}}));
    d = detect_game(archive);
    CHECK(d.engine == "love" && d.program == love_file && d.root == archive && d.engine_version == "0.10.2");
    CHECK(!d.playable); // 0.10 is another API; also not built here
    d = detect_game(love_file);
    CHECK(d.engine == "love" && d.program == love_file);

    // Fused Windows build: MZ program + appended ZIP beside love.dll and lua51.dll.
    const std::string fused = make_dir("love-fused");
    put(fs::join(fused, "Game.exe"), "MZ" + std::string(4094, '\0') + zip_of({{"main.lua", main}, {"conf.lua", conf}}));
    put(fs::join(fused, "love.dll"), "MZ");
    put(fs::join(fused, "lua51.dll"), "MZ");
    const auto probe = engines::probe_love(fused);
    CHECK(probe && probe->kind == engines::LoveGame::Kind::Fused && probe->version == "11.4");
    CHECK(probe && probe->program == fs::join(fused, "Game.exe"));
    // Without LÖVE's DLLs the same program is not taken for LÖVE.
    const std::string no_dll = make_dir("love-nodll");
    put(fs::join(no_dll, "Game.exe"), "MZ" + std::string(4094, '\0') + zip_of({{"main.lua", main}}));
    CHECK(!engines::probe_love(no_dll));
    // A ZIP without main.lua is no LÖVE game.
    const std::string empty = make_dir("love-nomain");
    put(fs::join(empty, "x.love"), zip_of({{"readme.txt", "x"}}));
    CHECK(!engines::probe_love(fs::join(empty, "x.love")));
}

static void renpy_tests()
{
    // Ren'Py 8 with vc_version.py.
    const std::string r8 = make_dir("renpy8");
    put(fs::join(r8, "game/archive.rpa"), "RPA-3.0 ");
    put(fs::join(r8, "renpy/vc_version.py"), "branch = 'fix'\nnightly = False\nofficial = True\n"
                                             "version = '8.2.3.24061702'\nversion_name = 'x'\n");
    put(fs::join(r8, "lib/py3-linux-x86_64/python"), "");
    Detection d = detect_game(r8);
    CHECK(d.engine == "renpy" && d.engine_version == "8.2.3" && d.engine_name == "Ren'Py 8.2.3");
    CHECK(d.root == r8);
    auto v = engines::renpy_version(r8);
    CHECK(v && v->python3 && engines::renpy_line(*v) == "renpy8");

    // Ren'Py 7.3 with version_tuple in __init__.py (Python 2): refused with a reason.
    const std::string r7 = make_dir("renpy7");
    put(fs::join(r7, "game/script.rpyc"), "RENPY RPC2");
    put(fs::join(r7, "renpy/__init__.py"), "import sys\nversion_tuple = (7, 3, 5, vc_version)\n");
    put(fs::join(r7, "lib/linux-x86_64/python"), "");
    d = detect_game(r7);
    CHECK(d.engine == "renpy" && d.engine_version == "7.3.5");
#ifndef AKENO_WITH_RENPY7
    CHECK(!d.playable && d.advice.find("Python 2.7") != std::string::npos);
#else
    CHECK(d.playable && d.note.find("Python 2.7") != std::string::npos);
#endif
    v = engines::renpy_version(r7);
    CHECK(v && !v->python3 && engines::renpy_line(*v) == "renpy7");

    // Only the lib folder tells (renpy/ shipped as .pyc only).
    const std::string rlib = make_dir("renpy-lib");
    put(fs::join(rlib, "game/script.rpyc"), "RENPY RPC2");
    put(fs::join(rlib, "lib/py3-windows-x86_64/python.exe"), "");
    v = engines::renpy_version(rlib);
    CHECK(v && v->major == 8 && v->python3);
    d = detect_game(rlib);
    CHECK(d.engine == "renpy" && d.engine_version.empty() && d.engine_name == "Ren'Py 8");

    // Ren'Py 6 (old version_tuple, Python 2).
    const std::string r6 = make_dir("renpy6");
    put(fs::join(r6, "game/script.rpyc"), "x");
    put(fs::join(r6, "renpy/__init__.py"), "version_tuple = (6, 99, 14, vc_version)\n");
    v = engines::renpy_version(r6);
    CHECK(v && v->major == 6 && v->minor == 99 && engines::renpy_line(*v) == "renpy6");

    // --- Ren'Py 7 runtime: version selection (6.99/7.x -> Ren'Py 7 on Python 2.7, 8.x -> Ren'Py 8) ---
    CHECK(engines::renpy_engine(*v) == "renpy7");
    CHECK(engines::renpy_engine(*engines::renpy_version(r7)) == "renpy7");
    CHECK(engines::renpy_engine(*engines::renpy_version(r8)) == "renpy8");
    CHECK(engines::renpy_engine(*engines::renpy_version(rlib)) == "renpy8");
    // The layout of Doki Doki Literature Club 1.1.1 (Ren'Py 6.99.12): vc_version.py holds only a number.
    const std::string ddlc = make_dir("renpy-ddlc");
    put(fs::join(ddlc, "game/scripts.rpa"), "RPA-3.0 ");
    put(fs::join(ddlc, "renpy/vc_version.py"), "vc_version = 4372\n");
    put(fs::join(ddlc, "renpy/__init__.py"), "import sys\nversion_tuple = (6, 99, 12, vc_version)\n");
    put(fs::join(ddlc, "lib/linux-x86_64/python"), "");
    put(fs::join(ddlc, "lib/windows-i686/python.exe"), "");
    v = engines::renpy_version(ddlc);
    CHECK(v && v->major == 6 && v->minor == 99 && v->patch == 12 && !v->python3);
    CHECK(v && engines::renpy_engine(*v) == "renpy7");
    d = detect_game(ddlc);
    CHECK(d.engine == "renpy" && d.engine_version == "6.99.12");
#ifdef AKENO_WITH_RENPY7
    CHECK(d.playable);
#else
    CHECK(!d.playable && d.advice.find("Python 2.7") != std::string::npos);
#endif
    // --- end Ren'Py 7 runtime ---
}

static void godot_tests()
{
    const std::string dir = make_dir("godot");
    put(fs::join(dir, "game3.pck"), pck(1, 3, 6, 0));
    auto pack = engines::godot_pack(fs::join(dir, "game3.pck"));
    CHECK(pack && pack->format == 1 && engines::godot_version_text(*pack) == "3.6.0" && !pack->embedded);
    Detection d = detect_game(fs::join(dir, "game3.pck"));
    CHECK(d.engine == "godot" && d.engine_version == "3.6.0" && d.engine_name == "Godot 3.6.0");

    put(fs::join(dir, "game4.pck"), pck(2, 4, 2, 1));
    pack = engines::godot_pack(fs::join(dir, "game4.pck"));
    CHECK(pack && pack->format == 2 && pack->major == 4 && pack->minor == 2 && pack->patch == 1);

    // Embedded: <program> <pack> <u64 size> "GDPC".
    const std::string body = pck(3, 4, 4, 0);
    std::string size(8, '\0');
    for (int i = 0; i < 8; ++i)
        size[i] = static_cast<char>(static_cast<std::uint64_t>(body.size()) >> (8 * i));
    put(fs::join(dir, "Game.exe"), "MZ" + std::string(1000, 'x') + body + size + "GDPC");
    pack = engines::godot_pack(fs::join(dir, "Game.exe"));
    CHECK(pack && pack->embedded && pack->offset == 1002 && engines::godot_version_text(*pack) == "4.4.0");

    // Not a pack.
    put(fs::join(dir, "junk.bin"), std::string(100, 'x'));
    CHECK(!engines::godot_pack(fs::join(dir, "junk.bin")));
    put(fs::join(dir, "bad.pck"), "GDPC" + u32(1) + u32(999) + u32(0) + u32(0));
    CHECK(!engines::godot_pack(fs::join(dir, "bad.pck")));
}

static void dotnet_tests()
{
    const std::string dir = make_dir("dotnet");
    CHECK(engines::dotnet_framework(dir).empty());
    put(fs::join(dir, "FNA.dll"), "MZ");
    CHECK(engines::dotnet_framework(dir) == "FNA");
    const std::string mg = make_dir("monogame");
    put(fs::join(mg, "MonoGame.Framework.dll"), "MZ");
    CHECK(engines::dotnet_framework(mg) == "MonoGame");
}

static void registry_tests()
{
    for (const char *id : {"love", "renpy", "godot", "dotnet"})
        CHECK(runtime_by_id(id) != nullptr);
#ifndef AKENO_WITH_LOVE
    CHECK(!runtime_integrated("love")); // default builds: off until it at least links for the PS5
#endif
}

int main()
{
    love_tests();
    renpy_tests();
    godot_tests();
    dotnet_tests();
    registry_tests();
    fs::remove_tree(kBase);
    std::printf("engines: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
