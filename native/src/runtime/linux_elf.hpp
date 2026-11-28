// Akeno Gaming Hub - checks a Linux x86-64 program against Akeno's Linux runtime before it is installed or started.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reads only the ELF file (headers, program headers, the dynamic section and its strings; nothing is executed) and
// answers: is it a program the runtime can map (64-bit x86-64, position independent, dynamically linked against glibc, no
// thread-local storage of its own), and can every library in its DT_NEEDED list be satisfied: by the runtime itself (libc,
// libm, libpthread, libdl, librt, libz), by a library Akeno provides virtually (OpenAL; SDL3/EGL/GL only with OpenGL), or
// by a file the game ships (RUNPATH/RPATH with $ORIGIN, lib/, lib64/, x86_64/, next to the program; checked recursively).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace akeno::linuxelf
{

struct ElfInfo
{
    bool x86_64 = false;    // ELF64, little endian, EM_X86_64
    unsigned type = 0;      // ET_EXEC 2, ET_DYN 3
    bool interpreter = false; // PT_INTERP: started by a dynamic loader (a program, not a library)
    std::string interpreter_path;
    bool tls = false;       // PT_TLS
    bool dynamic = false;   // PT_DYNAMIC
    bool pie_flag = false;  // DF_1_PIE
    std::vector<std::string> needed;
    std::vector<std::string> runpath; // DT_RUNPATH, else DT_RPATH, split at ':'
    std::string soname;
};

// The ELF facts of `path`; nullopt with `error` when it is not a readable ELF file.
std::optional<ElfInfo> read_elf(const std::string &path, std::string &error);

// What the runtime of this build provides (from the build flags; tests pass their own).
struct Provided
{
    bool loader = false; // the generic runtime (libc family, zlib, OpenAL)
    bool sdl2 = false;   // libSDL2-2.0.so.0 bridged to Akeno's own SDL2
    bool gl = false;     // SDL3, EGL, GLX/GL (PokeMMO's adapters over ps5-opengl)
    bool cxx = false;    // libstdc++.so.6 and libgcc_s.so.1 shipped with Akeno (the guest's /lib); a bundled copy wins
};
Provided provided_by_build();

enum class Source
{
    Runtime, // Akeno's Linux ABI
    Virtual, // a library Akeno implements (OpenAL, SDL2, ...)
    Bundled, // a file in the game's folders
    Missing,
};

struct Library
{
    std::string name;
    Source source = Source::Missing;
    std::string path;     // bundled: absolute path
    std::string needed_by; // the file whose DT_NEEDED names it
    bool blocking = false; // missing and the program cannot work without it (graphics, C++ runtime)
    std::string note;      // German, for missing ones
};

enum class Verdict
{
    Ready,        // every library satisfied (still experimental: nothing is tested on a PS5)
    Experimental, // starts, but calls into the missing libraries are refused
    Unsupported,  // cannot run: wrong format or a blocking library is missing
};

struct Check
{
    Verdict verdict = Verdict::Unsupported;
    std::string program;                   // absolute path of the checked file
    std::vector<Library> libraries;        // every library reached, in load order
    std::vector<std::string> library_dirs; // folders (relative to the game root) where bundled libraries were found
    std::vector<std::string> problems;     // German sentences, most important first
    std::string summary;                   // one German line for the UI
};

// Checks `program` (inside `game_root`, which bounds where bundled libraries may come from).
Check check_program(const std::string &program, const std::string &game_root, const Provided &provided);

// The main Linux program of a game folder (up to two levels down), or "" when there is none: an x86-64 ELF with an
// interpreter, not a shared library; a name ending in .x86_64 or without a dot wins, then the largest file.
std::string find_program(const std::string &folder);

const char *verdict_label(Verdict verdict); // German

} // namespace akeno::linuxelf
