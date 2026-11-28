// Akeno Gaming Hub - the Java runtime's game side (see java.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/java.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "play/wine_launch.hpp"

#include "miniz.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace akeno::java
{

// ---------------------------------------------------------------------------------------------
// Manifest

Manifest parse_manifest(const std::string &text)
{
    // Join continuation lines first (a line starting with one space continues the previous one).
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at <= text.size())
    {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty() && line[0] == ' ' && !lines.empty())
            lines.back() += line.substr(1);
        else
            lines.push_back(line);
        at = end + 1;
    }
    Manifest m;
    for (const std::string &line : lines)
    {
        if (line.empty())
            break; // the main section ends at the first empty line; per-entry sections follow
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string name = lower(trim(line.substr(0, colon)));
        const std::string value = trim(line.substr(colon + 1));
        if (name == "main-class")
            m.main_class = value;
        else if (name == "class-path")
            m.class_path = value;
        else if (name == "add-opens")
            m.add_opens = value;
        else if (name == "add-exports")
            m.add_exports = value;
        else if (name == "enable-native-access")
            m.enable_native_access = value;
        else if (name == "launcher-agent-class")
            m.launcher_agent = value;
        else if (name == "splashscreen-image")
            m.splash = value;
    }
    return m;
}

namespace
{

// "a/./b/../c" -> "a/c"; false when it climbs above its start.
bool normalize_relative(const std::string &path, std::string &out)
{
    std::vector<std::string> parts;
    for (const std::string &part : split(path, '/'))
    {
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
        {
            if (parts.empty())
                return false;
            parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    out.clear();
    for (const std::string &part : parts)
        out += (out.empty() ? "" : "/") + part;
    return true;
}

std::string percent_decode(const std::string &text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '%' && i + 2 < text.size() && std::isxdigit(static_cast<unsigned char>(text[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(text[i + 2])))
        {
            out += static_cast<char>(std::stoi(text.substr(i + 1, 2), nullptr, 16));
            i += 2;
        }
        else
            out += text[i];
    }
    return out;
}

bool is_within(const std::string &path, const std::string &root)
{
    return path == root || starts_with(path, root.back() == '/' ? root : root + "/");
}

} // namespace

std::vector<std::string> manifest_class_path(const Manifest &manifest, const std::string &jar, const std::string &root)
{
    std::vector<std::string> out;
    const std::string base = fs::parent(jar);
    for (const std::string &word : split(manifest.class_path, ' '))
    {
        const std::string entry = percent_decode(trim(word));
        if (entry.empty() || entry[0] == '/' || entry.find(':') != std::string::npos)
            continue; // absolute paths and URLs (file:, http:) stay out
        std::string relative;
        if (!normalize_relative(fs::join(base.substr(root.size()), entry), relative))
            continue;
        const std::string path = relative.empty() ? root : fs::join(root, relative);
        if (is_within(path, root) && std::find(out.begin(), out.end(), path) == out.end())
            out.push_back(path);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------
// JAR inspection

int java_version_of_major(int major) { return major >= 45 + 4 ? major - 44 : (major >= 45 ? 1 : 0); }

namespace
{

// Up to `limit` bytes of entry `index`, streamed (the entry may be far larger).
std::string read_entry_prefix(mz_zip_archive &zip, mz_uint index, std::size_t limit)
{
    std::string data;
    mz_zip_reader_extract_iter_state *state = mz_zip_reader_extract_iter_new(&zip, index, 0);
    if (!state)
        return data;
    data.resize(limit);
    std::size_t got = 0;
    while (got < limit)
    {
        const std::size_t n = mz_zip_reader_extract_iter_read(state, data.data() + got, limit - got);
        if (n == 0)
            break;
        got += n;
    }
    mz_zip_reader_extract_iter_free(state);
    data.resize(got);
    return data;
}

bool native_library_name(const std::string &lower_name)
{
    return ends_with(lower_name, ".so") || ends_with(lower_name, ".dll") || ends_with(lower_name, ".dylib") ||
           ends_with(lower_name, ".jnilib") || lower_name.find(".so.") != std::string::npos;
}

} // namespace

JarInfo inspect_jar(const std::string &path)
{
    JarInfo info;
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_file(&zip, path.c_str(), 0))
        return info;
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    int scanned = 0;
    bool any_class = false;
    for (mz_uint i = 0; i < count && i < 200000; ++i)
    {
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&zip, i, &stat) || stat.m_is_directory)
            continue;
        const std::string name = stat.m_filename;
        const std::string folded = lower(name);
        if (folded == "meta-inf/manifest.mf" && stat.m_uncomp_size < 1024 * 1024)
        {
            info.has_manifest = true;
            info.manifest = parse_manifest(read_entry_prefix(zip, i, static_cast<std::size_t>(stat.m_uncomp_size)));
            continue;
        }
        if (starts_with(name, "org/lwjgl/"))
            info.lwjgl = true;
        else if (starts_with(name, "com/badlogic/gdx/"))
            info.libgdx = true;
        else if (starts_with(name, "arc/backend/sdl/"))
            info.arc_sdl = true;
        else if (starts_with(name, "javafx/"))
            info.javafx = true;
        if (native_library_name(folded) && info.natives.size() < 64)
            info.natives.push_back(name);
        if (!ends_with(name, ".class") || starts_with(name, "META-INF/versions/"))
            continue;
        any_class = true;
        // Class-file version from the header of every class (8 bytes each), and the constant
        // pool of a bounded number of classes for desktop AWT/Swing references.
        const bool deep = !info.awt && scanned < 400 && stat.m_uncomp_size < 512 * 1024;
        const std::string data = read_entry_prefix(zip, i, deep ? static_cast<std::size_t>(stat.m_uncomp_size) : 8);
        if (data.size() >= 8 && static_cast<unsigned char>(data[0]) == 0xCA && static_cast<unsigned char>(data[1]) == 0xFE &&
            static_cast<unsigned char>(data[2]) == 0xBA && static_cast<unsigned char>(data[3]) == 0xBE)
        {
            const int major = static_cast<unsigned char>(data[6]) << 8 | static_cast<unsigned char>(data[7]);
            info.class_major = std::max(info.class_major, major);
        }
        if (deep)
        {
            ++scanned;
            if (data.find("java/awt/") != std::string::npos || data.find("javax/swing/") != std::string::npos)
                info.awt = true;
        }
    }
    mz_zip_reader_end(&zip);
    info.valid = any_class || info.has_manifest;
    if (!info.manifest.splash.empty())
        info.awt = true; // the launcher shows a splash screen through AWT
    return info;
}

std::string find_main_jar(const std::string &folder, const std::string &program, std::string &error)
{
    if (!program.empty())
    {
        std::string relative;
        if (program[0] == '/' || !normalize_relative(program, relative) || relative.empty())
        {
            error = "Der Programmpfad im Profil ist ungültig: " + program;
            return {};
        }
        const std::string path = fs::join(folder, relative);
        if (!fs::is_file(path))
        {
            error = "Die JAR-Datei fehlt: " + program;
            return {};
        }
        return path;
    }
    std::vector<std::string> candidates;
    const auto scan = [&](const std::string &dir) {
        for (const fs::Entry &entry : fs::list(dir))
            if (!entry.directory && ends_with(lower(entry.name), ".jar"))
            {
                const std::string path = fs::join(dir, entry.name);
                if (!inspect_jar(path).manifest.main_class.empty())
                    candidates.push_back(path);
            }
    };
    scan(folder);
    if (candidates.empty())
        for (const fs::Entry &entry : fs::list(folder))
            if (entry.directory && entry.name[0] != '.' && entry.name != "lib" && entry.name != "libs")
                scan(fs::join(folder, entry.name));
    if (candidates.size() == 1)
        return candidates.front();
    error = candidates.empty() ? "Im Spielordner liegt keine startbare JAR-Datei (mit Main-Class)"
                               : "Im Spielordner liegen mehrere startbare JAR-Dateien; das Profil muss eine wählen";
    return {};
}

int java_home_version(const std::string &java_home)
{
    const auto text = fs::read_file(fs::join(java_home, "release"), 64 * 1024);
    if (!text)
        return 0;
    for (const std::string &line : split(*text, '\n'))
        if (starts_with(line, "JAVA_VERSION="))
        {
            std::string value = trim(line.substr(13));
            if (!value.empty() && value.front() == '"')
                value = value.substr(1);
            int version = 0;
            for (char c : value)
            {
                if (!std::isdigit(static_cast<unsigned char>(c)))
                    break;
                version = version * 10 + (c - '0');
            }
            // "1.8.0_402" is Java 8.
            if (version == 1 && starts_with(value, "1."))
                version = std::atoi(value.c_str() + 2);
            return version;
        }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Launch plans

std::vector<std::string> console_options(int heap_mb, const std::string &saves)
{
    const int heap = std::clamp(heap_mb > 0 ? heap_mb : 512, 64, 3072);
    return {
        "-Xint",                      // the mode the port passed on the console (README "Current status")
        "-XX:UseAVX=0",
        "-XX:UseSSE=2",
        "-Xms16m",
        "-Xmx" + std::to_string(heap) + "m",
        "-XX:CompressedClassSpaceSize=64m",
        "-Xshare:off",
        "-XX:+UseSerialGC",
        "-XX:ActiveProcessorCount=2",
        "-XX:-UsePerfData",
        "-XX:ErrorFile=" + fs::join(saves, "hs_err_%p.log"),
        "-Duser.timezone=UTC",
    };
}

bool plan_launch(const GameProfile &profile, const std::string &java_home, bool console, Launch &out,
                 std::string &error)
{
    Launch plan;
    plan.java_home = java_home;
    if (java_home.empty() || !fs::is_dir(java_home))
    {
        error = "Die Java-Runtime fehlt (" + (java_home.empty() ? std::string("kein Java-Verzeichnis") : java_home) + ")";
        return false;
    }
    const KnownGame *known = known_game(profile.id);
    plan.heap_mb = known ? known->heap_mb : 512;
    std::vector<std::string> options;
    if (starts_with(profile.program, "class:"))
    {
        // A game without a runnable JAR: "class:<main class>", every JAR of the folder (and
        // lib/) on the class path, in name order.
        plan.main_class = trim(profile.program.substr(6));
        for (const std::string &dir : {profile.folder, fs::join(profile.folder, "lib")})
        {
            std::vector<std::string> jars;
            for (const fs::Entry &entry : fs::list(dir))
                if (!entry.directory && ends_with(lower(entry.name), ".jar"))
                    jars.push_back(fs::join(dir, entry.name));
            std::sort(jars.begin(), jars.end());
            plan.classpath.insert(plan.classpath.end(), jars.begin(), jars.end());
        }
        if (plan.classpath.empty())
            plan.classpath.push_back(profile.folder); // loose classes
    }
    else
    {
        plan.jar = find_main_jar(profile.folder, profile.program, error);
        if (plan.jar.empty())
            return false;
        const JarInfo info = inspect_jar(plan.jar);
        if (!info.valid)
        {
            error = "Keine lesbare JAR-Datei: " + fs::leaf(plan.jar);
            return false;
        }
        plan.main_class = known && *known->main_class ? known->main_class : info.manifest.main_class;
        plan.jar_mode = !plan.main_class.empty() && plan.main_class == info.manifest.main_class;
        // As "java -jar": only the JAR itself; the JDK reads its Class-Path attribute.
        plan.classpath.push_back(plan.jar);
    }
    for (char c : plan.main_class)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '$'))
        {
            error = "Ungültiger Klassenname: " + plan.main_class;
            return false;
        }
    if (plan.main_class.empty())
    {
        error = "Die JAR-Datei nennt keine Main-Class";
        return false;
    }
    if (console)
        options = console_options(plan.heap_mb, profile.saves);
    else
        options.push_back("-Xmx" + std::to_string(plan.heap_mb) + "m");
    std::string cp;
    for (const std::string &entry : plan.classpath)
        cp += (cp.empty() ? "" : ":") + entry;
    options.push_back("-Djava.class.path=" + cp);
    // Settings, saves and caches of the game land in its saves folder (Java's home directory).
    options.push_back("-Duser.home=" + profile.saves);
    options.push_back("-Djava.io.tmpdir=" + fs::join(profile.saves, "tmp"));
    // What "java" itself sets; some games read it to find their own JAR.
    options.push_back("-Dsun.java.command=" + (plan.jar.empty() ? plan.main_class : plan.jar));
    if (!play::split_wine_arguments(profile.arguments, plan.arguments))
    {
        error = "Die Startargumente im Profil sind ungültig";
        return false;
    }
    plan.options = std::move(options);
    plan.workdir = profile.workdir.empty() ? (plan.jar.empty() ? profile.folder : fs::parent(plan.jar))
                                           : fs::join(profile.folder, profile.workdir);
    std::string relative;
    if (!profile.workdir.empty() && (!normalize_relative(profile.workdir, relative) || !fs::is_dir(plan.workdir)))
    {
        error = "Der Arbeitsordner im Profil ist ungültig: " + profile.workdir;
        return false;
    }
    plan.log = fs::join(profile.saves, "java.log");
    out = std::move(plan);
    return true;
}

std::string play_blocker(const JarInfo &jar, int runtime_version, bool console)
{
    const int needed = java_version_of_major(jar.class_major);
    if (needed > 0 && runtime_version > 0 && needed > runtime_version)
        return "Das Spiel braucht Java " + std::to_string(needed) + ", die Runtime hat Java " +
               std::to_string(runtime_version);
    if (jar.javafx)
        return "Das Spiel nutzt JavaFX; JavaFX ist in keiner Akeno-Java-Runtime enthalten";
    if (!console)
        return {};
    if (jar.awt)
        return "Das Spiel nutzt Swing/AWT (Desktop-Fenster); der PS5-Port der JVM enthält nur ein kopfloses "
               "ImageIO-Teilstück, kein Desktop-AWT";
    if (jar.arc_sdl)
        return "Das Spiel nutzt Arc mit SDL2-Backend; dessen Natives (sdl-arc mit GLEW, arc mit SoLoud) gibt es für "
               "die PS5 noch nicht, und sie brauchen OpenGL über ps5-opengl";
    if (jar.lwjgl || jar.libgdx)
        return "Das Spiel nutzt LWJGL/libGDX; deren Natives (lwjgl, glfw, openal) müssen fest in Akeno eingebaut "
               "werden, wie ProsperoCraft es für Vulkan tut; für OpenGL gibt es das noch nicht";
    if (!jar.natives.empty())
        return "Die JAR enthält native Bibliotheken (" + fs::leaf(jar.natives.front()) +
               (jar.natives.size() > 1 ? " u. a." : "") + "), die der PS5-Port nicht nachladen kann";
    return {};
}

// ---------------------------------------------------------------------------------------------
// Known games

const std::vector<KnownGame> &known_games()
{
    static const std::vector<KnownGame> games = {
        {"mindustry", "Mindustry", "Anuke", "GPL-3.0", "https://mindustrygame.github.io/",
         // GitHub's stable address for the newest release asset; the asset name is fixed by the
         // build (desktop/build.gradle: archiveFileName = "${appName}.jar").
         "https://github.com/Anuken/Mindustry/releases/latest/download/Mindustry.jar", "jar", "Mindustry.jar", "",
         1024, 17, "Arc-Engine mit SDL2-Backend: OpenGL über GLEW, Ton über SoLoud",
         "Arc-Natives libsdl-arc64.so (SDL2, GLEW, OpenGL) und libarc64.so (SoLoud/miniaudio) für die PS5 bauen, "
         "OpenGL über ps5-opengl, Arcs SharedLibraryLoader auf eingebaute Bibliotheken umstellen",
         "Mindustry desktop/build.gradle:3,58,61; README.md:23,71; Arc backends/backend-sdl/build.gradle:84-98, "
         "backend-sdl/src/arc/backend/sdl/jni/SDL.java:113-128, arc-core/build.gradle:68-90"},
        {"stendhal", "Stendhal", "Arianne-Projekt", "GPL-2.0-or-later", "https://stendhalgame.org/",
         "https://arianne-project.org/download/stendhal.zip", "zip", "stendhal-starter.jar", "", 512, 8,
         "Swing/AWT-Desktop-Client (Java2D)",
         "Ein Desktop-AWT/Swing für die PS5 (Java2D-Pipeline, Fenster, Schrift, Eingabe); der Port hat es nicht. "
         "Der offizielle Web-Client (stendhalgame.org/client/stendhal.html) passt zur HTML5-Runtime",
         "Stendhal README.md:42,52; src/games/stendhal/client/stendhal.java:20-30,257"},
    };
    return games;
}

const KnownGame *known_game(const std::string &id)
{
    for (const KnownGame &game : known_games())
        if (id == game.id)
            return &game;
    return nullptr;
}

GameProfile make_profile(const KnownGame &game, const std::string &folder)
{
    GameProfile p;
    p.id = game.id;
    p.title = game.title;
    p.developer = game.developer;
    p.engine = "java";
    p.runtime = "java";
    p.folder = folder;
    p.saves = fs::join(library_dir(game.id), "saves");
    p.program = game.jar;
    p.source = std::string("akeno:") + game.id;
    p.owned_files = true;
    return p;
}

} // namespace akeno::java
