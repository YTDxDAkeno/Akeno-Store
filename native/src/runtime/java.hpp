// Akeno Gaming Hub - the Java runtime's game side: JAR inspection, launch plans, known games.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Nothing here starts a JVM (that is src/play/java_backend.cpp, behind AKENO_WITH_JAVA); this
// part only reads files and decides, so the host tests cover it completely.
//
// On the PS5 the JVM is the OpenJDK 25 port of ps5-java25-homebrew, the one ProsperoCraft
// ships. Its HotSpot and core natives are linked statically into the title that uses it
// (Development/tools/package_java25_jni.py:82-83, 245-255), and only the class library and its
// data (lib/modules, conf/, lib/security/, legal/) are files, under assets/java25/ of the title
// (same tool, 151-167). Akeno takes those files from ProsperoCraft's signed release as the
// component "jvm" (play/components.cpp); the VM code would have to be built into Akeno's own
// eboot from the same pinned source. See docs/runtimes/java.md.
#pragma once

#include "play/library.hpp"

#include <optional>
#include <string>
#include <vector>

namespace akeno::java
{

// The main attributes of META-INF/MANIFEST.MF (JAR File Specification: 72-byte lines,
// continuation lines start with one space; names are case-insensitive).
struct Manifest
{
    std::string main_class;
    std::string class_path;   // space separated relative URLs
    std::string add_opens;    // "java.base/java.lang ..." (honoured by LauncherHelper for -jar)
    std::string add_exports;
    std::string enable_native_access;
    std::string launcher_agent;
    std::string splash;       // SplashScreen-Image (needs AWT)
};
Manifest parse_manifest(const std::string &text);
// The Class-Path entries resolved against the JAR's folder; entries that are absolute, URLs or
// climb above `root` are left out (a game must not reach outside its own folder).
std::vector<std::string> manifest_class_path(const Manifest &manifest, const std::string &jar, const std::string &root);

// What a JAR needs, read from its entries and a bounded number of class files (never run).
struct JarInfo
{
    bool valid = false;           // a ZIP with at least one class or a manifest
    bool has_manifest = false;
    Manifest manifest;
    int class_major = 0;          // highest class-file major version seen (61 = Java 17, 69 = Java 25)
    std::vector<std::string> natives; // native libraries packed in the JAR (.so/.dll/.dylib/.jnilib)
    bool lwjgl = false;           // org/lwjgl/ (LWJGL 3 or 2)
    bool libgdx = false;          // com/badlogic/gdx/
    bool arc_sdl = false;         // arc/backend/sdl/ (Mindustry's Arc engine with its SDL2 backend)
    bool awt = false;             // classes refer to java/awt/ or javax/swing/ (desktop AWT/Swing)
    bool javafx = false;          // javafx/
};
JarInfo inspect_jar(const std::string &path);
// Java version of a class-file major version (61 -> 17); 0 for unknown.
int java_version_of_major(int major);

// The JAR in a game folder Akeno should start: `program` when set (relative), else the only JAR
// with a Main-Class at the top or one level below; "" when none or ambiguous (with `error`).
std::string find_main_jar(const std::string &folder, const std::string &program, std::string &error);

// Feature version from <java_home>/release (JAVA_VERSION="25.0.4" -> 25), 0 when unreadable.
int java_home_version(const std::string &java_home);

// How the play mode starts one game.
struct Launch
{
    std::string java_home;
    std::string jar;                    // absolute, "" when started by main class
    std::string main_class;             // from the profile or the manifest
    bool jar_mode = false;              // started like "java -jar" (the manifest's Main-Class, Add-Opens, agents)
    std::vector<std::string> classpath; // absolute
    std::vector<std::string> options;   // JavaVMOption strings, -Djava.class.path included
    std::vector<std::string> arguments; // String[] args of main
    std::string workdir;                // absolute; the process changes into it before the VM starts
    std::string log;                    // <saves>/java.log: the game's stdout and stderr
    int heap_mb = 0;
};

// Options for the PS5 port as its own startup probe passes them (interpreter, SSE2 only, Serial
// GC, no CDS, two processors, no perf data; java25/probe/startup.cpp:138-156), with the heap the
// game needs. Only for the console; the host JDK keeps its defaults.
std::vector<std::string> console_options(int heap_mb, const std::string &saves);

// The plan for `profile`: JAR (or main class in `program` as "class:<name>"), class path,
// options, arguments. `console` selects the port's options. False with `error` (German).
bool plan_launch(const GameProfile &profile, const std::string &java_home, bool console, Launch &out,
                 std::string &error);

// Why this game cannot run with the Java runtime of this build (German), "" when nothing known
// stops it. `runtime_version` is the JVM's feature version (25 for the PS5 port).
std::string play_blocker(const JarInfo &jar, int runtime_version, bool console);

// Java games Akeno knows, each from its official download only.
struct KnownGame
{
    const char *id;          // library id
    const char *title;
    const char *developer;
    const char *license;
    const char *page;        // official page
    const char *download;    // official download (HTTPS); the publisher states no checksum
    const char *archive;     // "jar" (the download is the JAR) or "zip" (unpacked into game/)
    const char *jar;         // the JAR to start, relative to the game folder
    const char *main_class;  // "" = the JAR's Main-Class
    int heap_mb;
    int java;                // minimum Java feature version
    const char *toolkit;     // what it draws and plays sound with (German)
    const char *ps5;         // what is missing on the PS5 (German)
    const char *evidence;    // where the facts come from (upstream file:line)
};
const std::vector<KnownGame> &known_games();
const KnownGame *known_game(const std::string &id);
// The start profile of a known game whose files are in `folder` (<library>/<id>/game).
GameProfile make_profile(const KnownGame &game, const std::string &folder);

} // namespace akeno::java
