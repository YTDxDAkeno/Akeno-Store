// Akeno Gaming Hub - integrated runtimes and format detection.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/runtimes.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "runtime/engines.hpp" // ---- LÖVE / Ren'Py / Godot / .NET detection
#include "runtime/linux_elf.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace akeno
{

const std::vector<RuntimeInfo> &akeno_runtimes()
{
    static const std::vector<RuntimeInfo> runtimes = {
        {"native", "Native PS5-Titel", "Ports und Recompilations aus dem signierten ProsperoStore und RecompStore",
         "ProsperoStore-Katalogvertrag (Ed25519), RecompStore", "Installieren, aktualisieren und direkt starten",
         RuntimeState::Integrated},
        {"easyrpg", "RPG Maker 2000/2003", "Spiele aus RPG Maker 2000 und 2003 (RPG_RT.ldb)",
         "EasyRPG Player 0.8.1.1 und liblcf 0.8.1 (GPL-3.0 / MIT), in Akeno eingebaut",
#ifdef AKENO_WITH_EASYRPG
         "In Akeno eingebaut: Spielmodus im Vollbild, DualSense, WAV- und MIDI-Ton. Noch nicht: MP3/OGG-Musik, "
         "Texte außer Windows-1252 (japanische Originale)",
         RuntimeState::Integrated
#else
         "In diesem Build nicht enthalten", RuntimeState::Planned
#endif
        },
        // ---- RPG Maker XP/VX/VX Ace (mkxp-z, native/tools/mkxpz.sh)
        {"mkxpz", "RPG Maker XP/VX/VX Ace", "Spiele aus RPG Maker XP, VX und VX Ace (RGSS 1–3), Pokémon-Essentials-Spiele",
         "mkxp-z 2.4.2 (GPL-2.0-or-later) mit Ruby 3.1.3 (BSD-2-Clause/Ruby), braucht OpenGL über ps5-opengl",
#if defined(AKENO_WITH_MKXPZ) && defined(AKENO_HOST)
         "Linux-Host (Testweg, mit eigenem Testspiel geprüft). Das RTP als eigene Kopie nach <Daten>/rtp/xp, vx, vxace",
         RuntimeState::Integrated
#elif defined(AKENO_WITH_MKXPZ)
         "In Akeno eingebaut, auf der PS5 ungetestet: mkxp-z mit Ruby 3.1 über ps5-opengl. Jeder Startschritt steht "
         "in akeno.log ([mkxp-z] stage). Das RTP als eigene Kopie nach /data/akeno/rtp/xp, vx, vxace",
         RuntimeState::Integrated
#else
         "Geplant: PS5-Build von Ruby und mkxp-z auf der OpenGL-Grundlage (ps5-opengl) steht aus",
         RuntimeState::Planned
#endif
        },
        // ---- end RPG Maker XP/VX/VX Ace
        {"windows", "Windows x86/x64", "Windows-Spiele (PE32/PE64), Unity-Mono/IL2CPP- und GameMaker-Windows-Builds",
         "Wine im eigenen Titel nach dem Aufbau von Prospero Win (LGPL-2.1): ntdll.prx, Wine-Treiber für VideoOut, "
         "Pad und Audio, i386-Übersetzer, DXVK/Zink",
#if defined(AKENO_WITH_WINE) && defined(AKENO_HOST)
         "Linux-Host (nur zum Testen): startet das Programm mit dem Wine des Systems, falls installiert",
         RuntimeState::Integrated, nullptr},
#elif defined(AKENO_WITH_WINE)
         "In Akeno eingebaut, auf der PS5 ungetestet: Wine aus Prospero Win 0.3.0 im Spielmodus. Braucht die "
         "Komponente „wine“ (rund 170 MB, wird geladen) und ein auf dem PC vorbereitetes Wine-Präfix",
         RuntimeState::Integrated, "wine"},
#else
         "Geplant: braucht die Wine-PRX-Module (rund 170 MB) und ihre Erprobung auf der Konsole", RuntimeState::Planned,
         "wine"},
#endif
        {"linux", "Linux x86-64 (ELF)", "Linux-Builds von Spielen (PIE, glibc), PokeMMO mit eigenem Profil",
         "ELF-Loader mit Linux-ABI nach PokeMMO Prospero (GPL-3.0) und PokeMMO-NX (MIT), OpenGL über ps5-opengl (Mesa)",
#if defined(AKENO_WITH_LINUX) && defined(AKENO_LINUX_GL)
         "Experimentell, in Akeno eingebaut (kompiliert, auf dem Linux-Host getestet, PS5 ungetestet): libc, libm, "
         "libpthread, libdl, librt, zlib, OpenAL, OpenGL über ps5-opengl; C++-Laufzeit muss im Spielordner liegen",
         RuntimeState::Integrated
#elif defined(AKENO_WITH_LINUX)
         "Experimentell, GL fehlt noch: in Akeno eingebaut (kompiliert, auf dem Linux-Host getestet, PS5 ungetestet) für "
         "Programme mit libc, libm, libpthread, libdl, librt, zlib und OpenAL. Ohne ps5-opengl kein Bild für OpenGL-Spiele "
         "wie PokeMMO",
         RuntimeState::Integrated
#else
         "In diesem Build nicht enthalten", RuntimeState::Planned
#endif
        },
        {"java", "Java / JVM / LWJGL", "Java-Desktop-Spiele (JAR), libGDX- und LWJGL-Spiele",
         "OpenJDK-25-Port für die PS5 (ps5-java25-homebrew, GPL-2.0 mit Classpath-Ausnahme), Interpreter-Modus",
#if defined(AKENO_WITH_JAVA) && defined(AKENO_HOST)
         "Linux-Host (nur zum Testen): startet JAR-Spiele mit der JVM des installierten JDK im Akeno-Prozess",
         RuntimeState::Integrated, nullptr},
#elif defined(AKENO_WITH_JAVA)
         "In Akeno eingebaut, auf der PS5 ungetestet: HotSpot im eboot, Klassenbibliothek aus der Komponente „jvm“",
         RuntimeState::Integrated, "jvm"},
#else
         "Geplant: HotSpot des Ports muss in Akenos eboot gebaut werden (Java-Home ist im Port fest auf "
         "/app0/assets/java25); die Klassenbibliothek kommt als Komponente „jvm“ aus ProsperoCraft",
         RuntimeState::Planned, "jvm"},
#endif
        // --- html5 ---
        {"html5", "HTML5 / JavaScript / WebAssembly", "Heruntergeladene Web-Spiele, RPG Maker MV/MZ, Web-Exporte",
         "Akenos eigene Spiel-Runtime: QuickJS-ng (MIT, Interpreter ohne JIT) mit Canvas 2D, Web Audio, Gamepad API "
         "und localStorage auf SDL – kein Browser",
#ifdef AKENO_WITH_HTML5
         "In Akeno eingebaut, auf der PS5 ungetestet. Stufe 1: Canvas-2D-Spiele; WebGL, WebAssembly, IndexedDB und "
         "WebSockets fehlen noch",
         RuntimeState::Integrated},
#else
         "Geplant: Stufe 1 (Canvas 2D) ist gebaut, in diesem Build aber abgeschaltet (AKENO_HTML5=0)",
         RuntimeState::Planned},
#endif
        // --- end html5 ---
        // ---- LÖVE / Ren'Py / Godot / .NET (docs/runtimes/love.md, renpy.md, godot.md, dotnet.md)
        {"love", "LÖVE (Lua)", "LÖVE-Spiele: .love-Dateien, Ordner mit main.lua, Windows-Builds mit love.dll (fused)",
         "LÖVE 11.5 (zlib) mit LuaJIT 2.1 (MIT, auf der PS5 ohne JIT), SDL2, OpenAL Soft; braucht OpenGL über ps5-opengl",
#ifdef AKENO_WITH_LOVE
         "Nur auf dem Linux-Host (Testweg, mit eigenem Testspiel geprüft); PS5: LÖVE noch nicht für die Konsole gebaut. "
         "Spiele für LÖVE 0.10 und älter brauchen eine ältere LÖVE-Version, die fehlt",
         RuntimeState::Integrated
#else
         "Geplant: PS5-Build von LuaJIT und LÖVE auf Akenos SDL mit dem GL-Treiber von ps5-opengl steht aus",
         RuntimeState::Planned
#endif
        },
        {"godot", "Godot", "Godot-Spiele (.pck, Exporte mit eingebettetem Paket)",
         "Godot-Engine (MIT) mit eigener PS5-Plattformschicht, GLES3/Compatibility über ps5-opengl",
         "Geplant: eine PS5-Vorlage je Godot-Version (zuerst 3.6); die Paket-Version wird schon erkannt",
         RuntimeState::Planned},
        {"renpy", "Ren'Py / Python", "Visual Novels mit Ren'Py 8 (Python 3); Ren'Py 6/7 (Python 2.7) gesondert",
         "Ren'Py 8.5 (MIT) mit CPython 3.12 (PSF) und renpy.pygame (zlib/LGPL); braucht OpenGL über ps5-opengl",
#if defined(AKENO_WITH_RENPY7) && defined(AKENO_HOST) && !defined(AKENO_WITH_RENPY)
         "Ren'Py 7.8.7 (Python 2.7) für Ren'Py-6.99/7-Spiele: Testweg auf dem Linux-Host; Ren'Py 8 nicht in diesem Build",
         RuntimeState::Integrated
#elif defined(AKENO_WITH_RENPY7) && !defined(AKENO_WITH_RENPY)
         "Ren'Py 7.8.7 (Python 2.7) für Ren'Py-6.99/7-Spiele, auf der PS5 noch nicht gestartet (braucht den GL-Build); "
         "Ren'Py-8-Spiele noch nicht",
         RuntimeState::Integrated
#elif defined(AKENO_WITH_RENPY)
         "Nur auf dem Linux-Host (Testweg mit Ren'Pys Beispielspiel „The Question“); PS5: CPython und Ren'Py-Module "
         "noch nicht für die Konsole gebaut",
         RuntimeState::Integrated
#else
         "Geplant: CPython 3.12 statisch für die PS5 und Ren'Pys Module auf Akenos SDL mit GL stehen aus",
         RuntimeState::Planned
#endif
        },
        {"dotnet", ".NET / Mono", ".NET-Spiele (FNA, MonoGame, XNA)",
         "Mono (MIT), FNA/FNA3D (Ms-PL/zlib) über ps5-opengl; Windows-Builds über die Windows-Runtime",
         "Geplant (nach LÖVE, Ren'Py und Godot): Mono mit Interpreter für die PS5 selbst bauen",
         RuntimeState::Planned},
        // ---- end LÖVE / Ren'Py / Godot / .NET
        {"retro", "Konsolen-ROMs und Disc-Images", "Eigene Dumps von NES bis PS2",
         "libretro-Kerne im Spielmodus (GPL); Recomp-Ports aus RecompStore bleiben native Titel",
         "Geplant", RuntimeState::Planned},
    };
    return runtimes;
}

const RuntimeInfo *runtime_by_id(const std::string &id)
{
    for (const RuntimeInfo &info : akeno_runtimes())
        if (id == info.id)
            return &info;
    return nullptr;
}

bool runtime_integrated(const std::string &id)
{
    const RuntimeInfo *info = runtime_by_id(id);
    return info && info->state == RuntimeState::Integrated;
}

namespace
{

std::string read_at(const std::string &path, std::uint64_t offset, std::size_t count)
{
    std::string data;
    const int file = ::open(path.c_str(), O_RDONLY);
    if (file < 0)
        return data;
    data.resize(count);
    const ssize_t got = ::pread(file, data.data(), count, static_cast<off_t>(offset));
    ::close(file);
    data.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return data;
}

std::uint32_t le32(const std::string &d, std::size_t at)
{
    if (at + 4 > d.size())
        return 0;
    return static_cast<std::uint32_t>(static_cast<unsigned char>(d[at])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 1])) << 8 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 2])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(d[at + 3])) << 24;
}

// engine id, runtime id, format, evidence, readable engine name
Detection match(const char *engine, const char *runtime, const char *format, const char *evidence,
                const char *engine_name = "")
{
    Detection d;
    d.engine = engine;
    d.runtime = runtime;
    d.format = format;
    d.evidence = evidence;
    d.engine_name = *engine_name ? engine_name : format;
    d.playable = runtime_integrated(runtime);
    if (!d.playable)
    {
        const RuntimeInfo *info = runtime_by_id(runtime);
        d.advice = info ? std::string("Akeno-Runtime \"") + info->name + "\": " + info->detail
                        : std::string("Für dieses Format ist keine Akeno-Runtime vorgesehen.");
    }
    return d;
}

Detection rom(const char *system, const char *evidence, const char *platform = "")
{
    Detection d = match("rom", "retro", system, evidence);
    d.platform = platform;
    return d;
}

std::string printable(const std::string &raw)
{
    std::string out;
    for (char c : raw)
    {
        if (c == '\0')
            break;
        out += (static_cast<unsigned char>(c) >= 0x20 && static_cast<unsigned char>(c) < 0x7f) ? c : ' ';
    }
    return trim(out);
}

// "cdrom0:\SLUS_215.90;1" in SYSTEM.CNF -> "SLUS-21590".
std::string disc_serial(const std::string &area)
{
    for (const char *key : {"BOOT2", "BOOT"})
    {
        std::size_t at = area.find(key);
        while (at != std::string::npos)
        {
            const std::size_t slash = area.find('\\', at);
            if (slash != std::string::npos && slash - at < 32 && slash + 12 <= area.size())
            {
                std::string serial;
                for (std::size_t i = slash + 1; i < area.size() && serial.size() < 12 && area[i] != ';'; ++i)
                    if (std::isalnum(static_cast<unsigned char>(area[i])))
                        serial += static_cast<char>(std::toupper(static_cast<unsigned char>(area[i])));
                if (serial.size() == 9 && std::isalpha(static_cast<unsigned char>(serial[0])))
                    return serial.substr(0, 4) + "-" + serial.substr(4);
            }
            at = area.find(key, at + 1);
        }
    }
    return {};
}

// ---- LÖVE / Ren'Py (runtime/engines.hpp)
// Akeno's LÖVE runtime is 11.5: 11.x games run; 0.10 and older used another API (colours 0-255,
// other module names) and need an older LÖVE, which is not part of Akeno.
Detection love_game(const engines::LoveGame &love)
{
    const bool fused = love.kind == engines::LoveGame::Kind::Fused;
    Detection d = match("love", "love", fused ? "LÖVE-Spiel (Windows, fused)" : "LÖVE-Spiel",
                        fused                  ? "love.dll + Programm mit angehängtem ZIP"
                        : love.program.empty() ? "main.lua / conf.lua"
                                               : ".love mit main.lua",
                        "LÖVE");
    d.root = love.root;
    d.program = love.program;
    d.engine_version = love.version;
    if (!love.version.empty())
        d.engine_name = "LÖVE " + love.version;
    const int major = engines::love_major(love.version);
    if (d.playable && major != 0 && major < 11)
    {
        d.playable = false;
        d.advice = "Gemacht für LÖVE " + love.version +
                   "; Akeno bringt LÖVE 11.5 mit, ältere Versionen (0.10 und davor) haben eine andere API und fehlen noch";
    }
    else if (d.playable && major == 0)
        d.note = "conf.lua nennt keine LÖVE-Version; Akeno startet das Spiel mit LÖVE 11.5";
    return d;
}

// Ren'Py: the version from the game's own renpy/ folder decides the runtime line (8 = Python 3).
Detection renpy_game(const std::string &folder)
{
    Detection d = match("renpy", "renpy", "Ren'Py-Spiel", "game/*.rpa", "Ren'Py");
    d.root = folder;
    if (const auto version = engines::renpy_version(folder))
    {
        if (version->evidence.rfind("renpy/", 0) == 0)
            d.engine_version = std::to_string(version->major) + "." + std::to_string(version->minor) + "." +
                               std::to_string(version->patch);
        d.engine_name = d.engine_version.empty() ? "Ren'Py " + std::to_string(version->major)
                                                 : "Ren'Py " + d.engine_version;
        d.evidence = "game/*.rpa, " + version->evidence;
        // --- Ren'Py 7 runtime: 6.99/7.x play with Ren'Py 7.8 (Python 2.7), 8.x with Ren'Py 8.5 ---
        if (engines::renpy_engine(*version) == "renpy7")
        {
#ifdef AKENO_WITH_RENPY7
            d.note = d.engine_name + " läuft mit Python 2.7: Akeno spielt es mit Ren'Py 7.8.7 (CPython 2.7.18)";
#else
            d.playable = false;
            d.advice = d.engine_name +
                       " läuft mit Python 2.7; die Ren'Py-7-Laufzeit (Ren'Py 7.8 mit CPython 2.7) ist in diesem Build "
                       "nicht enthalten";
#endif
        }
#if defined(AKENO_WITH_RENPY7) && !defined(AKENO_WITH_RENPY)
        else
        {
            d.playable = false;
            d.advice = d.engine_name + " braucht Ren'Py 8 (Python 3); dieser Build enthält nur Ren'Py 7 (Python 2.7)";
        }
#endif
        // --- end Ren'Py 7 runtime ---
    }
    return d;
}
// ---- end LÖVE / Ren'Py

// ---- Linux x86-64 programs: the runtime's library check decides (runtime/linux_elf.hpp)
Detection linux_program(const std::string &program, const std::string &root)
{
    Detection d = match("linux-elf", "linux", "Linux-Programm (x86-64)", "ELF-Kopf und DT_NEEDED", "Linux");
    d.program = program;
    d.root = root;
    if (d.playable)
    {
        const linuxelf::Check check = linuxelf::check_program(program, root, linuxelf::provided_by_build());
        d.playable = check.verdict != linuxelf::Verdict::Unsupported;
        (d.playable ? d.note : d.advice) = check.summary;
    }
    return d;
}
// ---- end Linux

// The folder (this one or up to three levels below) that holds RPG_RT.ldb.
std::string rpgmaker_root(const std::string &path, int depth = 0)
{
    if (fs::is_file(fs::join(path, "RPG_RT.ldb")) || fs::is_file(fs::join(path, "rpg_rt.ldb")))
        return path;
    if (depth >= 3)
        return {};
    for (const fs::Entry &entry : fs::list(path))
        if (entry.directory && entry.name[0] != '.' && entry.name != "__MACOSX")
            if (std::string found = rpgmaker_root(fs::join(path, entry.name), depth + 1); !found.empty())
                return found;
    return {};
}

// --- RPG Maker XP/VX/VX Ace (mkxp-z): the folder with Game.rgss*a or Data/Scripts.r*data, up to three levels down ---
std::string rgss_root(const std::string &path, int depth = 0)
{
    for (const char *name : {"Game.rgss3a", "Data/Scripts.rvdata2", "Game.rgss2a", "Data/Scripts.rvdata", "Game.rgssad",
                             "Data/Scripts.rxdata"})
        if (fs::is_file(fs::join(path, name)))
            return path;
    if (depth >= 3)
        return {};
    for (const fs::Entry &entry : fs::list(path))
        if (entry.directory && entry.name[0] != '.' && entry.name != "__MACOSX" && entry.name != "Data" &&
            entry.name != "Graphics" && entry.name != "Audio")
            if (std::string found = rgss_root(fs::join(path, entry.name), depth + 1); !found.empty())
                return found;
    return {};
}
// --- end RPG Maker XP/VX/VX Ace

Detection detect_file(const std::string &path)
{
    const std::string name = lower(fs::leaf(path));
    const std::string ext = name.find('.') == std::string::npos ? "" : name.substr(name.rfind('.'));
    const std::string head = read_at(path, 0, 4096);
    const auto u8 = [&](std::size_t at) { return at < head.size() ? static_cast<unsigned char>(head[at]) : 0u; };

    // Cartridge ROMs: header magic or checksums, not only the extension.
    if (head.size() >= 4 && head.compare(0, 4, "NES\x1a") == 0)
        return rom("NES ROM (iNES)", "iNES-Kopf", "nes");
    if ((ext == ".z64" || ext == ".n64" || ext == ".v64") && head.size() >= 0x40 &&
        (head.compare(0, 4, "\x80\x37\x12\x40") == 0 || head.compare(0, 4, "\x37\x80\x40\x12") == 0 ||
         head.compare(0, 4, "\x40\x12\x37\x80") == 0))
    {
        // Bring the header to big-endian (.z64) order to read its title and game code.
        std::string h = head.substr(0, 0x40);
        if (head[0] == '\x37')
            for (std::size_t i = 0; i + 1 < h.size(); i += 2)
                std::swap(h[i], h[i + 1]);
        else if (head[0] == '\x40')
            for (std::size_t i = 0; i + 3 < h.size(); i += 4)
            {
                std::swap(h[i], h[i + 3]);
                std::swap(h[i + 1], h[i + 2]);
            }
        Detection d = rom("Nintendo 64 ROM", "N64-Byte-Order-Signatur", "n64");
        d.game_title = printable(h.substr(0x20, 20));
        d.game_id = printable(h.substr(0x3B, 4));
        return d;
    }
    if ((ext == ".gb" || ext == ".gbc") && head.size() >= 0x150)
    {
        unsigned sum = 0;
        for (std::size_t i = 0x134; i < 0x14D; ++i)
            sum += u8(i);
        if (((0u - sum - 25u) & 0xFF) == u8(0x14D))
            return rom(u8(0x143) & 0x80 ? "Game Boy Color ROM" : "Game Boy ROM", "Header-Prüfsumme");
    }
    if (ext == ".gba" && head.size() >= 0xC0 && u8(0xB2) == 0x96)
    {
        Detection d = rom("Game Boy Advance ROM", "GBA-Header", "gba");
        d.game_title = printable(head.substr(0xA0, 12));
        d.game_id = printable(head.substr(0xAC, 4));
        return d;
    }
    if ((ext == ".sfc" || ext == ".smc"))
        return rom("Super Nintendo ROM", "Dateityp .sfc/.smc", "snes");
    if (ext == ".md" || ext == ".gen" || ext == ".smd")
        return rom("Mega Drive ROM", "Dateityp");
    if (ext == ".nds" && head.size() >= 0x160 && u8(0x15C) == 0x56 && u8(0x15D) == 0xCF)
    {
        Detection d = rom("Nintendo DS ROM", "NDS-Logo-Prüfsumme", "nds");
        d.game_title = printable(head.substr(0, 12));
        d.game_id = printable(head.substr(0x0C, 4));
        return d;
    }
    if (ext == ".pce")
        return rom("PC Engine HuCard", "Dateityp");
    if (ext == ".a26" || ext == ".a78" || ext == ".lnx")
        return rom("Atari ROM", "Dateityp");
    if (ext == ".cso" || (ext == ".iso" && read_at(path, 0x8000 + 8, 8) == "PSP GAME"))
        return rom("PSP-Image", "PSP-Volume-Kennung", "psp");
    if (ext == ".iso" || ext == ".gcm" || ext == ".rvz" || ext == ".wbfs")
    {
        const bool cube = head.size() >= 0x20 && le32(head, 0x1C) == 0x3D9F33C2u;
        const bool wii = !cube && head.size() >= 0x1C && le32(head, 0x18) == 0xA39E1C5Du;
        if (cube || wii)
        {
            Detection d = cube ? rom("GameCube-Disc-Image", "GameCube-Disc-Header", "gamecube")
                               : rom("Wii-Disc-Image", "Wii-Disc-Header", "wii");
            d.game_id = printable(head.substr(0, 6));
            d.game_title = printable(head.substr(0x20, 64));
            return d;
        }
        if (ext == ".rvz" || ext == ".wbfs")
            return rom("GameCube/Wii-Image", "Dateityp");
        if (read_at(path, 0xFD90000 + 0x10000, 20) == "MICROSOFT*XBOX*MEDIA" ||
            read_at(path, 0x2080000 + 0x10000, 20) == "MICROSOFT*XBOX*MEDIA")
            return rom("Xbox-360-Disc-Image (XGD2/XGD3)", "XDVDFS-Volume im Spielbereich", "xbox360");
        if (read_at(path, 32 * 2048, 20) == "MICROSOFT*XBOX*MEDIA")
            return rom("Xbox-Disc-Image (XDVDFS)", "XDVDFS-Volume", "xbox");
        const std::string pvd = read_at(path, 16 * 2048, 2048);
        if (pvd.size() > 40 && pvd.compare(1, 5, "CD001") == 0)
        {
            const std::string system = pvd.substr(8, 32);
            if (system.find("PLAYSTATION") != std::string::npos)
            {
                // PS2 discs carry SYSTEM.CNF with BOOT2; PS1 with BOOT. Read the root names only.
                const std::string area = read_at(path, 0, 2 * 1024 * 1024);
                Detection d = area.find("BOOT2") != std::string::npos
                                  ? rom("PlayStation-2-Disc-Image", "ISO 9660 + SYSTEM.CNF BOOT2", "ps2")
                                  : rom("PlayStation-Disc-Image", "ISO 9660 System PLAYSTATION", "psx");
                d.game_id = disc_serial(area);
                d.game_title = printable(pvd.substr(40, 32)); // the volume identifier
                return d;
            }
            return rom("ISO-9660-Image (unbekanntes System)", "ISO 9660");
        }
    }
    if (ext == ".cue" || ext == ".chd" || ext == ".pbp")
        return rom("CD-Image (cue/chd/pbp)", "Dateityp");
    if (ext == ".gdi" || ext == ".cdi")
        return rom("Dreamcast-Image", "Dateityp");
    if (ext == ".xci" && head.size() >= 0x104 && head.compare(0x100, 4, "HEAD") == 0)
        return rom("Switch-Cartridge-Image", "XCI-Header", "switch");
    if (ext == ".nsp" && head.compare(0, 4, "PFS0") == 0)
        return rom("Switch-Paket", "PFS0-Header", "switch");
    if (ext == ".xex")
        return rom("Xbox-360-Titel", "Dateityp", "xbox360");
    if (ext == ".swf" && head.size() >= 3 &&
        (head.compare(0, 3, "FWS") == 0 || head.compare(0, 3, "CWS") == 0 || head.compare(0, 3, "ZWS") == 0))
        return match("flash", "", "Flash-Film (SWF)", "SWF-Signatur", "Adobe Flash");
    if (ext == ".p8" || ends_with(name, ".p8.png"))
        return match("pico8", "", "PICO-8-Cartridge", "Dateityp", "PICO-8");
    if (ext == ".d64" || ext == ".t64" || ext == ".prg" || ext == ".crt")
        return rom("Commodore-64-Image", "Dateityp");
    if (ext == ".jad" || (ext == ".jar" && head.compare(0, 2, "PK") == 0 &&
                          read_at(path, 0, 256 * 1024).find("MIDlet-") != std::string::npos))
        return match("j2me", "java", "Java-ME-Spiel (MIDlet)", "MIDlet-Manifest", "Java ME");
    if (ext == ".jar" && head.compare(0, 2, "PK") == 0)
        return match("java", "java", "Java-Desktop-JAR", "ZIP mit Java-Klassen", "Java");
    if (head.size() >= 64 && head.compare(0, 2, "MZ") == 0)
    {
        const std::uint32_t pe = le32(head, 0x3C);
        const std::string coff = read_at(path, pe, 6);
        if (coff.size() == 6 && coff.compare(0, 4, std::string("PE\0\0", 4)) == 0)
        {
            const unsigned machine = static_cast<unsigned char>(coff[4]) | static_cast<unsigned char>(coff[5]) << 8;
            return match(machine == 0x8664 ? "windows-x64" : "windows-x86", "windows",
                         machine == 0x8664 ? "Windows-Programm (x86-64)" : "Windows-Programm (x86)", "PE-Signatur",
                         "Windows");
        }
    }
    if (head.size() >= 20 && head.compare(0, 4, "\x7f" "ELF") == 0)
        return linux_program(path, fs::parent(path));
    // ---- LÖVE / Godot (runtime/engines.hpp)
    if (head.size() >= 4 && head.compare(0, 4, "GDPC") == 0)
    {
        Detection d = match("godot", "godot", "Godot-Paket (PCK)", "GDPC-Kopf", "Godot");
        if (const auto pack = engines::godot_pack(path))
        {
            d.engine_version = engines::godot_version_text(*pack);
            d.engine_name = "Godot " + d.engine_version;
        }
        return d;
    }
    if (ext == ".love")
        if (const auto love = engines::probe_love(path))
            return love_game(*love);
    // ---- end LÖVE / Godot
    if (ext == ".rpa" || ext == ".rpyc")
        return match("renpy", "renpy", "Ren'Py-Archiv", "Dateityp", "Ren'Py");
    if ((ext == ".html" || ext == ".htm") && contains_folded(head, "<html"))
        return match("html5", "html5", "HTML5-Spiel", "HTML-Dokument", "HTML5");
    return {};
}

bool pe_program(const std::string &path, bool &x64)
{
    const std::string head = read_at(path, 0, 64);
    if (head.size() < 64 || head.compare(0, 2, "MZ") != 0)
        return false;
    const std::string coff = read_at(path, le32(head, 0x3C), 6);
    if (coff.size() != 6 || coff.compare(0, 4, std::string("PE\0\0", 4)) != 0)
        return false;
    const unsigned machine = static_cast<unsigned char>(coff[4]) | static_cast<unsigned char>(coff[5]) << 8;
    x64 = machine == 0x8664;
    return machine == 0x8664 || machine == 0x14c;
}

// Programs that are only a front door: chosen when the folder has nothing else.
bool secondary_program(const std::string &name)
{
    const std::string n = lower(name);
    for (const char *part : {"launcher", "config", "settings", "setup", "editor", "server"})
        if (n.find(part) != std::string::npos)
            return true;
    return false;
}

WindowsProgram find_in(const std::string &folder, int depth)
{
    struct Candidate
    {
        std::string path, stem;
        std::uint64_t size = 0;
        bool x64 = false, secondary = false;
    };
    std::vector<Candidate> found;
    std::vector<std::string> folders;
    for (const fs::Entry &entry : fs::list(folder))
    {
        if (entry.name.empty() || entry.name[0] == '.' || entry.name == "__MACOSX")
            continue;
        const std::string full = fs::join(folder, entry.name);
        if (entry.directory)
        {
            folders.push_back(full);
            continue;
        }
        Candidate c;
        if (!ends_with(lower(entry.name), ".exe") || windows_helper_program(entry.name) || !pe_program(full, c.x64))
            continue;
        c.path = full;
        c.stem = entry.name.substr(0, entry.name.size() - 4);
        c.size = fs::file_size(full).value_or(0);
        c.secondary = secondary_program(entry.name);
        found.push_back(std::move(c));
    }
    if (found.empty())
    {
        // Download ZIPs often wrap the game in one more folder ("Game 1.0/Game.exe").
        if (folders.size() == 1 && depth < 2)
            return find_in(folders.front(), depth + 1);
        return {};
    }
    const auto has_dir = [&](const std::string &name) { return fs::is_dir(fs::join(folder, name)); };
    const auto has_file = [&](const std::string &name) { return fs::is_file(fs::join(folder, name)); };
    const Candidate *pick = nullptr;
    std::string engine = "Windows";
    // Unity: the player that has its <Name>_Data folder beside it.
    for (const Candidate &c : found)
        if (has_dir(c.stem + "_Data") && (!pick || c.size > pick->size))
            pick = &c;
    if (pick)
        engine = has_file("GameAssembly.dll") ? "Unity IL2CPP (Windows)"
                 : has_dir(pick->stem + "_Data/Managed") || has_dir("MonoBleedingEdge") ? "Unity Mono (Windows)"
                                                                                       : "Unity (Windows)";
    // Godot: the export beside its .pck.
    for (const Candidate &c : found)
        if (!pick && has_file(c.stem + ".pck"))
        {
            pick = &c;
            engine = "Godot (Windows)";
        }
    if (!pick)
    {
        for (const Candidate &c : found)
            if (!pick || (pick->secondary && !c.secondary) || (pick->secondary == c.secondary && c.size > pick->size))
                pick = &c;
        if (has_file("data.win"))
            engine = "GameMaker (Windows)";
        else if (has_file("nw.dll") || has_file("nw_elf.dll"))
            engine = "NW.js (Windows)";
        else if (has_file("SDL2.dll") || has_file("SDL3.dll"))
            engine = "SDL (Windows)";
        // ---- .NET (runtime/engines.hpp)
        else if (const std::string dotnet = engines::dotnet_framework(folder); !dotnet.empty())
            engine = dotnet + " (Windows, .NET)";
        // ---- end .NET
    }
    WindowsProgram out;
    out.path = pick->path;
    out.engine_name = engine;
    out.x64 = pick->x64;
    return out;
}

} // namespace

bool windows_helper_program(const std::string &file_name)
{
    const std::string n = lower(file_name);
    for (const char *start : {"unins", "uninst", "install", "vcredist", "vc_redist", "dxsetup", "dxwebsetup",
                              "dotnet", "ndp4", "oalinst", "physx", "directx", "unitycrashhandler", "crashpad_handler",
                              "crashreport", "crashhandler", "crashsender", "notification_helper", "ue4prereq",
                              "ueprereq", "easyanticheat", "be_service", "beservice"})
        if (starts_with(n, start))
            return true;
    for (const char *part : {"redist", "setup.exe", "_setup", "-setup", "prereq"})
        if (n.find(part) != std::string::npos)
            return true;
    return false;
}

WindowsProgram find_windows_program(const std::string &folder)
{
    if (!fs::is_dir(folder))
        return {};
    return find_in(folder, 0);
}

Detection detect_game(const std::string &path)
{
    if (!fs::is_dir(path))
        return detect_file(path);
    // Engine layouts in a folder (also one to three levels down, as in most download ZIPs).
    if (const std::string root = rpgmaker_root(path); !root.empty())
    {
        Detection d = match("rpgmaker2k", "easyrpg", "RPG-Maker-2000/2003-Spiel", "RPG_RT.ldb", "RPG Maker 2000/2003");
        d.root = root;
        return d;
    }
    // RPG Maker XP / VX / VX Ace (RGSS 1-3): encrypted archive or Data/Scripts, next to Game.ini;
    // also one to three levels down (download ZIPs of Pokémon fan games hold a game folder).
    if (const std::string root = rgss_root(path); !root.empty())
    {
        const auto has = [&](const char *name) { return fs::is_file(fs::join(root, name)); };
        const bool mkxpz = has("mkxp.json");
        const char *engine = nullptr, *name = nullptr, *evidence = nullptr;
        if (has("Game.rgss3a") || has("Data/Scripts.rvdata2"))
            engine = "rpgmakervxace", name = "RPG Maker VX Ace", evidence = "Game.rgss3a / Scripts.rvdata2";
        else if (has("Game.rgss2a") || has("Data/Scripts.rvdata"))
            engine = "rpgmakervx", name = "RPG Maker VX", evidence = "Game.rgss2a / Scripts.rvdata";
        else if (has("Game.rgssad") || has("Data/Scripts.rxdata"))
            engine = "rpgmakerxp", name = "RPG Maker XP", evidence = "Game.rgssad / Scripts.rxdata";
        if (engine)
        {
            Detection d = match(engine, "mkxpz", (std::string(name) + "-Spiel").c_str(), evidence,
                                mkxpz ? (std::string(name) + " (mkxp-z)").c_str() : name);
            d.root = root;
            return d;
        }
    }
    for (const char *base : {"", "www/"})
    {
        if (fs::is_file(fs::join(path, std::string(base) + "js/rpg_core.js")))
            return match("rpgmakermv", "html5", "RPG-Maker-MV-Spiel", "js/rpg_core.js", "RPG Maker MV");
        if (fs::is_file(fs::join(path, std::string(base) + "js/rmmz_core.js")))
            return match("rpgmakermz", "html5", "RPG-Maker-MZ-Spiel", "js/rmmz_core.js", "RPG Maker MZ");
    }
    // ---- LÖVE / Ren'Py (runtime/engines.hpp)
    if (fs::is_dir(fs::join(path, "renpy")) || fs::is_dir(fs::join(path, "game")))
        for (const fs::Entry &entry : fs::list(fs::join(path, "game")))
            if (ends_with(entry.name, ".rpa") || ends_with(entry.name, ".rpy") || ends_with(entry.name, ".rpyc"))
                return renpy_game(path);
    // A fused Windows build stays with the Windows runtime while the LÖVE runtime is not part of the build.
    if (const auto love = engines::probe_love(path))
        if (love->kind != engines::LoveGame::Kind::Fused || runtime_integrated("love") || !runtime_integrated("windows"))
            return love_game(*love);
    // ---- end LÖVE / Ren'Py
    if (fs::is_file(fs::join(path, "index.html")))
    {
        const std::string head = read_at(fs::join(path, "index.html"), 0, 8192);
        Detection d = match("html5", "html5", "HTML5-Spiel", "index.html", "HTML5");
        if (contains_folded(head, "godot"))
            d.engine_name = "Godot (Web-Export)";
        else if (contains_folded(head, "unityloader") || contains_folded(head, "createunityinstance"))
            d.engine_name = "Unity (WebGL)";
        else if (contains_folded(head, "renpy"))
            d.engine_name = "Ren'Py (Web)";
        return d;
    }
    // A Windows game folder: its main program decides (find_windows_program).
    const WindowsProgram program = find_windows_program(path);
    for (const fs::Entry &entry : fs::list(path))
        if (!entry.directory && ends_with(lower(entry.name), ".pck"))
            if (Detection d = detect_file(fs::join(path, entry.name)); d.engine == "godot")
            {
                // A Godot Windows export (program + .pck) runs in the Windows runtime until the
                // Godot runtime is part of Akeno.
                if (program.path.empty() || runtime_integrated("godot") || !runtime_integrated("windows"))
                    return d;
                break;
            }
    // ---- Linux runtime: a Linux build (also beside a Windows build in a multi-platform folder) is taken when the
    // library check lets it run, or when there is no Windows program to fall back to.
    if (const std::string linux_path = linuxelf::find_program(path); !linux_path.empty())
        if (Detection d = linux_program(linux_path, path); d.playable || program.path.empty())
            return d;
    // ---- end Linux runtime
    if (!program.path.empty())
    {
        Detection d = detect_file(program.path);
        d.engine_name = program.engine_name;
        d.program = program.path;
        d.root = fs::parent(program.path);
        return d;
    }
    for (const fs::Entry &entry : fs::list(path))
        if (!entry.directory)
        {
            Detection d = detect_file(fs::join(path, entry.name));
            if (!d.engine.empty())
                return d;
        }
    return {};
}

namespace
{

// Words the catalog uses for each platform.
std::vector<std::string> platform_words(const std::string &platform)
{
    if (platform == "n64")
        return {"n64", "nintendo 64", ".z64"};
    if (platform == "gamecube")
        return {"gamecube", "gcn"};
    if (platform == "wii")
        return {"wii"};
    if (platform == "ps2")
        return {"ps2", "playstation 2"};
    if (platform == "psx")
        return {"ps1", "psx", "playstation"};
    if (platform == "psp")
        return {"psp", "ulus", "ules"};
    if (platform == "gba")
        return {"gba", "game boy advance"};
    if (platform == "nds")
        return {"nds", "nintendo ds"};
    if (platform == "xbox360")
        return {"xbox 360", "xbox360"};
    if (platform == "xbox")
        return {"original xbox", "xbox version", "(xbox)", "xbox"};
    if (platform == "switch")
        return {"switch"};
    if (platform == "snes")
        return {"snes", "super nintendo"};
    if (platform == "nes")
        return {"nes"};
    return {};
}

std::vector<std::string> title_words(const std::string &title)
{
    static const char *ignore[] = {"the", "and", "for", "game", "version", "disc", "edition"};
    std::vector<std::string> words;
    std::string word;
    for (char c : lower(title) + " ")
    {
        if (std::isalnum(static_cast<unsigned char>(c)))
            word += c;
        else if (!word.empty())
        {
            bool skip = word.size() < 3;
            for (const char *w : ignore)
                skip = skip || word == w;
            if (!skip)
                words.push_back(word);
            word.clear();
        }
    }
    return words;
}

} // namespace

std::vector<PortCandidate> match_ports(const Detection &dump, const std::vector<std::string> &texts)
{
    std::vector<PortCandidate> out;
    if (dump.platform.empty())
        return out;
    const auto platform = platform_words(dump.platform);
    const auto words = title_words(dump.game_title);
    std::string serial = lower(dump.game_id);
    std::string compact = serial;
    compact.erase(std::remove(compact.begin(), compact.end(), '-'), compact.end());
    for (std::size_t i = 0; i < texts.size(); ++i)
    {
        const std::string &text = texts[i];
        int score = 0;
        if (serial.size() >= 9 && (text.find(serial) != std::string::npos || text.find(compact) != std::string::npos))
            score += 100; // the catalog names this exact disc
        bool on_platform = false;
        for (const std::string &w : platform)
            on_platform = on_platform || text.find(w) != std::string::npos;
        if (!on_platform && score == 0)
            continue;
        int hits = 0;
        for (const std::string &w : words)
            hits += text.find(w) != std::string::npos;
        if (hits > 0)
            score += 10 * hits + (on_platform ? 5 : 0);
        if (score >= 15)
            out.push_back({i, score});
    }
    std::sort(out.begin(), out.end(), [](const PortCandidate &a, const PortCandidate &b) { return a.score > b.score; });
    return out;
}

std::vector<LocalGame> scan_local_games(const std::vector<std::string> &folders)
{
    std::vector<LocalGame> games;
    for (const std::string &folder : folders)
        for (const fs::Entry &entry : fs::list(folder))
        {
            if (entry.name.empty() || entry.name[0] == '.' || games.size() >= 500)
                continue;
            LocalGame game;
            game.path = fs::join(folder, entry.name);
            game.name = entry.name;
            game.detection = detect_game(game.path);
            if (!entry.directory)
                game.size = fs::file_size(game.path).value_or(0);
            if (!game.detection.engine.empty())
                games.push_back(std::move(game));
        }
    return games;
}

} // namespace akeno
