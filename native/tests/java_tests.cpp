// Akeno Gaming Hub - host tests for the Java runtime's game side (runtime/java.cpp) and its
// registry entries. No JVM is started here (that is tests/java/run.sh, `make java-test`).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/components.hpp"
#include "runtime/java.hpp"
#include "runtime/runtimes.hpp"

#include "miniz.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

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

static std::string temp_dir(const char *name)
{
    const std::string dir = "/tmp/akeno-java-tests-" + std::to_string(::getpid()) + "/" + name;
    fs::remove_tree(dir);
    fs::make_dirs(dir);
    return dir;
}

// A class file header of `major` followed by constant-pool-like text.
static std::string fake_class(int major, const std::string &text)
{
    std::string data = "\xCA\xFE\xBA\xBE";
    data += '\0';
    data += '\0';
    data += static_cast<char>(major >> 8);
    data += static_cast<char>(major & 0xFF);
    return data + text;
}

static void write_jar(const std::string &path, const std::vector<std::pair<std::string, std::string>> &entries)
{
    mz_zip_archive zip{};
    CHECK(mz_zip_writer_init_file(&zip, path.c_str(), 0));
    for (const auto &[name, data] : entries)
        CHECK(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
    CHECK(mz_zip_writer_finalize_archive(&zip));
    mz_zip_writer_end(&zip);
}

static void test_manifest()
{
    // 72-byte lines with continuation, CRLF, case-insensitive names, main section only.
    const auto m = java::parse_manifest("Manifest-Version: 1.0\r\nmain-class: com.example.game.Desktop\r\n Launcher\r\n"
                                        "Class-Path: lib/a.jar lib/b%20c.jar\r\n ../escape.jar /abs.jar file:/x.jar\r\n"
                                        "Add-Opens: java.base/java.lang\r\n\r\nName: x/Y.class\r\nMain-Class: no.Such\r\n");
    CHECK(m.main_class == "com.example.game.DesktopLauncher");
    CHECK(m.add_opens == "java.base/java.lang");
    const auto cp = java::manifest_class_path(m, "/games/g/game.jar", "/games/g");
    CHECK(cp.size() == 2);
    CHECK(cp.size() == 2 && cp[0] == "/games/g/lib/a.jar" && cp[1] == "/games/g/lib/b c.jar");
    // A JAR one level down may name its sibling folder, but not the folder above the game.
    const auto m2 = java::parse_manifest("Class-Path: ../lib/x.jar ../../y.jar\n");
    const auto cp2 = java::manifest_class_path(m2, "/games/g/bin/game.jar", "/games/g");
    CHECK(cp2.size() == 1 && cp2[0] == "/games/g/lib/x.jar");
    CHECK(java::java_version_of_major(52) == 8);
    CHECK(java::java_version_of_major(61) == 17);
    CHECK(java::java_version_of_major(69) == 25);
    CHECK(java::java_version_of_major(0) == 0);
}

static void test_inspect_and_blockers()
{
    const std::string dir = temp_dir("inspect");
    const std::string plain = fs::join(dir, "plain.jar");
    write_jar(plain, {{"META-INF/MANIFEST.MF", "Manifest-Version: 1.0\nMain-Class: demo.Main\n"},
                      {"demo/Main.class", fake_class(61, "java/lang/String")},
                      {"META-INF/versions/21/demo/Main.class", fake_class(65, "")}});
    const auto info = java::inspect_jar(plain);
    CHECK(info.valid && info.has_manifest);
    CHECK(info.manifest.main_class == "demo.Main");
    CHECK(info.class_major == 61); // multi-release entries do not raise the requirement
    CHECK(!info.awt && !info.lwjgl && info.natives.empty());
    CHECK(java::play_blocker(info, 25, true).empty());
    CHECK(java::play_blocker(info, 21, false).empty());
    CHECK(contains_folded(java::play_blocker(info, 11, false), "Java 17"));

    const std::string swing = fs::join(dir, "swing.jar");
    write_jar(swing, {{"META-INF/MANIFEST.MF", "Main-Class: s.App\n"},
                      {"s/App.class", fake_class(52, "\x01\x00\x13javax/swing/JFrame")}});
    const auto s = java::inspect_jar(swing);
    CHECK(s.awt && s.class_major == 52);
    CHECK(java::play_blocker(s, 21, false).empty()); // the host JDK has AWT
    CHECK(contains_folded(java::play_blocker(s, 25, true), "AWT"));

    const std::string arc = fs::join(dir, "arc.jar");
    write_jar(arc, {{"META-INF/MANIFEST.MF", "Main-Class: mindustry.desktop.DesktopLauncher\n"},
                    {"arc/backend/sdl/SdlApplication.class", fake_class(61, "")},
                    {"libsdl-arc64.so", "\x7f" "ELF"},
                    {"libarc64.so", "\x7f" "ELF"}});
    const auto a = java::inspect_jar(arc);
    CHECK(a.arc_sdl && a.natives.size() == 2);
    CHECK(contains_folded(java::play_blocker(a, 25, true), "Arc"));

    const std::string gdx = fs::join(dir, "gdx.jar");
    write_jar(gdx, {{"META-INF/MANIFEST.MF", "Main-Class: g.Desktop\n"},
                    {"com/badlogic/gdx/backends/lwjgl3/Lwjgl3Application.class", fake_class(55, "")},
                    {"org/lwjgl/system/Library.class", fake_class(52, "")},
                    {"linux/x64/org/lwjgl/liblwjgl.so", "\x7f" "ELF"}});
    const auto g = java::inspect_jar(gdx);
    CHECK(g.libgdx && g.lwjgl && g.class_major == 55);
    CHECK(contains_folded(java::play_blocker(g, 25, true), "LWJGL"));

    const std::string splash = fs::join(dir, "splash.jar");
    write_jar(splash, {{"META-INF/MANIFEST.MF", "Main-Class: x.Y\nSplashScreen-Image: splash.png\n"},
                       {"x/Y.class", fake_class(61, "")}});
    CHECK(java::inspect_jar(splash).awt);

    CHECK(!java::inspect_jar(fs::join(dir, "missing.jar")).valid);
    fs::write_atomic(fs::join(dir, "text.jar"), "not a zip");
    CHECK(!java::inspect_jar(fs::join(dir, "text.jar")).valid);
}

static void test_plan()
{
    const std::string root = temp_dir("plan");
    const std::string home = fs::join(root, "jdk");
    fs::make_dirs(fs::join(home, "lib"));
    fs::write_atomic(fs::join(home, "release"), "IMPLEMENTOR=\"x\"\nJAVA_VERSION=\"25.0.4\"\nOS_NAME=\"FreeBSD\"\n");
    CHECK(java::java_home_version(home) == 25);
    fs::write_atomic(fs::join(root, "old-release"), "");
    const std::string old = fs::join(root, "old");
    fs::make_dirs(old);
    fs::write_atomic(fs::join(old, "release"), "JAVA_VERSION=\"1.8.0_402\"\n");
    CHECK(java::java_home_version(old) == 8);
    CHECK(java::java_home_version(fs::join(root, "none")) == 0);

    const std::string game = fs::join(root, "game");
    fs::make_dirs(fs::join(game, "lib"));
    write_jar(fs::join(game, "Game.jar"), {{"META-INF/MANIFEST.MF", "Main-Class: demo.Main\nClass-Path: lib/dep.jar\n"},
                                           {"demo/Main.class", fake_class(61, "")}});
    write_jar(fs::join(game, "lib/dep.jar"), {{"dep/A.class", fake_class(61, "")}});

    GameProfile p;
    p.id = "demo";
    p.title = "Demo";
    p.runtime = "java";
    p.folder = game;
    p.saves = fs::join(root, "saves");
    p.arguments = "--windowed \"two words\"";
    std::string error;
    java::Launch plan;
    CHECK(java::plan_launch(p, home, true, plan, error));
    CHECK(plan.jar == fs::join(game, "Game.jar"));
    CHECK(plan.jar_mode);
    CHECK(plan.main_class == "demo.Main");
    CHECK(plan.classpath.size() == 1); // the JDK reads Class-Path itself, as with "java -jar"
    CHECK(plan.arguments.size() == 2 && plan.arguments[1] == "two words");
    CHECK(plan.workdir == game);
    CHECK(plan.log == fs::join(p.saves, "java.log"));
    const auto has = [&](const std::string &option) {
        for (const std::string &o : plan.options)
            if (o == option)
                return true;
        return false;
    };
    CHECK(has("-Xint") && has("-XX:+UseSerialGC") && has("-Xshare:off") && has("-Xmx512m"));
    CHECK(has("-Djava.class.path=" + fs::join(game, "Game.jar")));
    CHECK(has("-Duser.home=" + p.saves));
    CHECK(has("-Djava.io.tmpdir=" + fs::join(p.saves, "tmp")));

    // Host: the JDK's defaults, no console options.
    java::Launch host;
    CHECK(java::plan_launch(p, home, false, host, error));
    for (const std::string &o : host.options)
        CHECK(o != "-Xint");

    // Main class mode: every JAR of the folder and lib/, in name order.
    GameProfile c = p;
    c.program = "class:demo.Main";
    c.arguments.clear();
    java::Launch by_class;
    CHECK(java::plan_launch(c, home, false, by_class, error));
    CHECK(!by_class.jar_mode && by_class.jar.empty() && by_class.main_class == "demo.Main");
    CHECK(by_class.classpath.size() == 2 && by_class.classpath[0] == fs::join(game, "Game.jar") &&
          by_class.classpath[1] == fs::join(game, "lib/dep.jar"));

    // Refused: bad class names, paths leaving the folder, missing JDK, broken arguments.
    GameProfile bad = p;
    bad.program = "class:demo.Main;rm";
    CHECK(!java::plan_launch(bad, home, false, by_class, error));
    bad.program = "../outside.jar";
    CHECK(!java::plan_launch(bad, home, false, by_class, error));
    bad.program = "/etc/passwd";
    CHECK(!java::plan_launch(bad, home, false, by_class, error));
    CHECK(!java::plan_launch(p, fs::join(root, "nojdk"), false, by_class, error));
    CHECK(contains_folded(error, "Java-Runtime fehlt"));
    bad = p;
    bad.arguments = "\"unclosed";
    CHECK(!java::plan_launch(bad, home, false, by_class, error));
    bad = p;
    bad.workdir = "../..";
    CHECK(!java::plan_launch(bad, home, false, by_class, error));

    // Two runnable JARs: the profile has to choose.
    write_jar(fs::join(game, "Other.jar"), {{"META-INF/MANIFEST.MF", "Main-Class: other.Main\n"}});
    CHECK(!java::plan_launch(p, home, false, by_class, error));
    CHECK(contains_folded(error, "mehrere"));
    GameProfile chosen = p;
    chosen.program = "Other.jar";
    CHECK(java::plan_launch(chosen, home, false, by_class, error));
    CHECK(by_class.main_class == "other.Main");
}

static void test_known_games_and_registry()
{
    const auto *mindustry = java::known_game("mindustry");
    const auto *stendhal = java::known_game("stendhal");
    CHECK(mindustry && stendhal && !java::known_game("minecraft"));
    for (const auto &game : java::known_games())
    {
        CHECK(is_https_url(game.download));
        CHECK(valid_library_id(game.id));
        CHECK(*game.evidence && *game.ps5 && game.java >= 8);
        const GameProfile profile = java::make_profile(game, fs::join(library_dir(game.id), "game"));
        CHECK(profile.runtime == "java" && profile.program == game.jar && profile.owned_files);
        GameProfile parsed;
        CHECK(parse_profile(profile_json(profile), parsed) && parsed.program == game.jar);
    }
    CHECK(std::string(mindustry->jar) == "Mindustry.jar" && host_of(mindustry->download) == "github.com");
    CHECK(std::string(stendhal->jar) == "stendhal-starter.jar" && host_of(stendhal->download) == "arianne-project.org");

    // Registry: java stays Planned in this (default) build and needs the jvm component.
    const RuntimeInfo *info = runtime_by_id("java");
    CHECK(info && info->state == RuntimeState::Planned);
    const auto needed = required_components("java");
    CHECK(needed.size() == 1 && needed[0] == "jvm");
    const ComponentSpec *jvm = component_spec("jvm");
    CHECK(jvm && std::string(jvm->source) == "prosperostore:PPSA99874");
    CHECK(jvm && starts_with(jvm->marker, jvm->keep));
    // A JAR is still detected as a Java game.
    const std::string dir = temp_dir("detect");
    write_jar(fs::join(dir, "x.jar"), {{"META-INF/MANIFEST.MF", "Main-Class: a.B\n"}, {"a/B.class", fake_class(61, "")}});
    const Detection d = detect_game(fs::join(dir, "x.jar"));
    CHECK(d.engine == "java" && d.runtime == "java" && !d.playable);
}

int main()
{
    setenv("AKENO_DATA_DIR", ("/tmp/akeno-java-tests-" + std::to_string(::getpid()) + "/data").c_str(), 1);
    platform::init();
    test_manifest();
    test_inspect_and_blockers();
    test_plan();
    test_known_games_and_registry();
    fs::remove_tree("/tmp/akeno-java-tests-" + std::to_string(::getpid()));
    std::printf("java: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
