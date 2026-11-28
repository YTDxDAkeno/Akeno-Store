// Akeno Gaming Hub - Linux x86-64 program check (see linux_elf.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime/linux_elf.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"

#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <set>
#include <unistd.h>

namespace akeno::linuxelf
{

namespace
{

constexpr unsigned kExec = 2, kDyn = 3, kMachineX86_64 = 62;
constexpr std::uint32_t kLoad = 1, kDynamic = 2, kInterp = 3, kTls = 7;
constexpr std::int64_t kNeeded = 1, kStrtab = 5, kStrsz = 10, kSoname = 14, kRpath = 15, kRunpath = 29, kFlags1 = 0x6ffffffb;
constexpr std::uint64_t kFlag1Pie = 0x08000000;

class File
{
  public:
    explicit File(const std::string &path) : fd_(::open(path.c_str(), O_RDONLY)) {}
    ~File()
    {
        if (fd_ >= 0)
            ::close(fd_);
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    bool ok() const { return fd_ >= 0; }
    bool read(std::uint64_t offset, void *out, std::size_t bytes) const
    {
        return fd_ >= 0 && ::pread(fd_, out, bytes, static_cast<off_t>(offset)) == static_cast<ssize_t>(bytes);
    }
    std::string text(std::uint64_t offset, std::size_t limit) const
    {
        std::string out;
        char buffer[64];
        while (out.size() < limit)
        {
            const ssize_t got = fd_ >= 0 ? ::pread(fd_, buffer, sizeof buffer, static_cast<off_t>(offset + out.size())) : -1;
            if (got <= 0)
                break;
            const void *end = std::memchr(buffer, 0, static_cast<std::size_t>(got));
            out.append(buffer, end ? static_cast<const char *>(end) - buffer : got);
            if (end)
                return out;
        }
        return out.size() < limit ? out : std::string();
    }

  private:
    int fd_;
};

template <typename T> T at(const unsigned char *data, std::size_t offset)
{
    T value;
    std::memcpy(&value, data + offset, sizeof value);
    return value;
}

struct Known
{
    const char *prefix;
    Source source; // Runtime, or Virtual when the build has `needs`
    int needs;     // 0 loader, 1 sdl2, 2 gl
    const char *what;
};

// What the runtime knows by name. Runtime entries mirror the registry list in loader/src/linux_dl.c (providedByRegistry).
const Known kKnown[] = {
    {"libc.so.6", Source::Runtime, 0, "C-Bibliothek"},
    {"libm.so.6", Source::Runtime, 0, "Mathematik"},
    {"libdl.so.2", Source::Runtime, 0, "dlopen"},
    {"libpthread.so.0", Source::Runtime, 0, "Threads"},
    {"librt.so.1", Source::Runtime, 0, "Echtzeit"},
    {"libz.so.1", Source::Runtime, 0, "zlib"},
    {"ld-linux-x86-64.so.2", Source::Runtime, 0, "Dynamischer Lader"},
    {"libopenal.so", Source::Virtual, 0, "OpenAL (Akenos Software-Mischer)"},
    {"libSDL2-2.0.so", Source::Virtual, 1, "SDL 2 (Akenos eigenes SDL)"},
    {"libSDL3.so", Source::Virtual, 2, "SDL 3 (PokeMMO-Adapter)"},
    {"libEGL.so", Source::Virtual, 2, "EGL (ps5-opengl)"},
    {"libGLX.so", Source::Virtual, 2, "GLX (ps5-opengl)"},
    {"libGL.so", Source::Virtual, 2, "OpenGL (ps5-opengl)"},
    {"libgtk-3.so", Source::Virtual, 2, "GTK-Dateiauswahl (PokeMMO-Adapter)"},
};

bool starts(const std::string &text, const char *prefix) { return text.rfind(prefix, 0) == 0; }

// Missing libraries without which a program cannot work at all.
const char *blocking_reason(const std::string &name)
{
    if (starts(name, "libGL") || starts(name, "libEGL") || starts(name, "libGLES") || starts(name, "libOpenGL"))
        return "OpenGL fehlt in diesem Build (ps5-opengl noch nicht eingebunden)";
    if (starts(name, "libvulkan"))
        return "Vulkan gibt es in Akenos Linux-Runtime nicht";
    if (starts(name, "libSDL3") || starts(name, "libSDL2"))
        return "SDL fehlt in diesem Build";
    if (starts(name, "libstdc++") || starts(name, "libgcc_s"))
        return "C++-Laufzeit: muss im Spielordner liegen (lib/), Akeno liefert sie nicht";
    return nullptr;
}

const char *desktop_note(const std::string &name)
{
    if (starts(name, "libX") || starts(name, "libxcb") || starts(name, "libwayland"))
        return "Linux-Fenstersystem, gibt es auf der PS5 nicht";
    if (starts(name, "libasound") || starts(name, "libpulse"))
        return "Linux-Tonsystem, gibt es auf der PS5 nicht";
    if (starts(name, "libudev") || starts(name, "libdbus") || starts(name, "libsystemd"))
        return "Linux-Systemdienst, gibt es auf der PS5 nicht";
    if (starts(name, "libgtk") || starts(name, "libglib") || starts(name, "libgobject") || starts(name, "libgdk"))
        return "GTK/GLib, in Akeno nicht vorhanden";
    return "weder eingebaut noch im Spielordner";
}

std::string origin_expand(const std::string &entry, const std::string &origin)
{
    std::string out = entry;
    for (const char *token : {"${ORIGIN}", "$ORIGIN"})
        for (std::size_t at = out.find(token); at != std::string::npos; at = out.find(token))
            out.replace(at, std::strlen(token), origin);
    return out;
}

// Lexically normalized absolute path ("a/./b/../c" -> "a/c"); "" when it climbs above "/".
std::string normalize(const std::string &path)
{
    std::vector<std::string> parts;
    for (const std::string &part : split(path, '/'))
    {
        if (part.empty() || part == ".")
            continue;
        if (part == "..")
        {
            if (parts.empty())
                return {};
            parts.pop_back();
        }
        else
            parts.push_back(part);
    }
    std::string out;
    for (const std::string &part : parts)
        out += "/" + part;
    return out.empty() ? "/" : out;
}

bool inside(const std::string &path, const std::string &root)
{
    return path == root || (path.size() > root.size() && path.compare(0, root.size(), root) == 0 && path[root.size()] == '/');
}

} // namespace

std::optional<ElfInfo> read_elf(const std::string &path, std::string &error)
{
    File file(path);
    unsigned char header[64];
    if (!file.ok() || !file.read(0, header, sizeof header))
    {
        error = "Datei nicht lesbar";
        return std::nullopt;
    }
    if (std::memcmp(header, "\x7f" "ELF", 4) != 0)
    {
        error = "keine ELF-Datei";
        return std::nullopt;
    }
    ElfInfo info;
    info.type = at<std::uint16_t>(header, 16);
    info.x86_64 = header[4] == 2 && header[5] == 1 && at<std::uint16_t>(header, 18) == kMachineX86_64;
    if (!info.x86_64)
        return info; // nothing else is read from 32-bit or foreign files
    const std::uint64_t phoff = at<std::uint64_t>(header, 32);
    const unsigned phentsize = at<std::uint16_t>(header, 54), phnum = at<std::uint16_t>(header, 56);
    if (phentsize != 56 || phnum == 0 || phnum > 256)
    {
        error = "ungültige Programmköpfe";
        return std::nullopt;
    }
    std::vector<unsigned char> phdrs(static_cast<std::size_t>(phnum) * 56);
    if (!file.read(phoff, phdrs.data(), phdrs.size()))
    {
        error = "Programmköpfe nicht lesbar";
        return std::nullopt;
    }
    struct Load
    {
        std::uint64_t vaddr, offset, filesz;
    };
    std::vector<Load> loads;
    std::uint64_t dynamic_offset = 0, dynamic_size = 0;
    for (unsigned i = 0; i < phnum; ++i)
    {
        const unsigned char *p = phdrs.data() + static_cast<std::size_t>(i) * 56;
        const std::uint32_t type = at<std::uint32_t>(p, 0);
        const std::uint64_t offset = at<std::uint64_t>(p, 8), vaddr = at<std::uint64_t>(p, 16), filesz = at<std::uint64_t>(p, 32);
        if (type == kLoad)
            loads.push_back({vaddr, offset, filesz});
        else if (type == kDynamic)
        {
            info.dynamic = true;
            dynamic_offset = offset;
            dynamic_size = filesz;
        }
        else if (type == kInterp)
        {
            info.interpreter = true;
            info.interpreter_path = file.text(offset, std::min<std::uint64_t>(filesz, 256));
        }
        else if (type == kTls)
            info.tls = true;
    }
    if (!info.dynamic)
        return info;
    if (dynamic_size > 64 * 1024 || dynamic_size % 16)
    {
        error = "ungültiger dynamischer Abschnitt";
        return std::nullopt;
    }
    std::vector<unsigned char> dynamic(dynamic_size);
    if (!file.read(dynamic_offset, dynamic.data(), dynamic.size()))
    {
        error = "dynamischer Abschnitt nicht lesbar";
        return std::nullopt;
    }
    std::uint64_t strtab = 0, strsz = 0;
    std::vector<std::uint64_t> needed;
    std::uint64_t runpath = ~0ull, rpath = ~0ull, soname = ~0ull;
    for (std::size_t at_ = 0; at_ + 16 <= dynamic.size(); at_ += 16)
    {
        const std::int64_t tag = at<std::int64_t>(dynamic.data(), at_);
        const std::uint64_t value = at<std::uint64_t>(dynamic.data(), at_ + 8);
        if (tag == 0)
            break;
        if (tag == kNeeded && needed.size() < 64)
            needed.push_back(value);
        else if (tag == kStrtab)
            strtab = value;
        else if (tag == kStrsz)
            strsz = value;
        else if (tag == kRunpath)
            runpath = value;
        else if (tag == kRpath)
            rpath = value;
        else if (tag == kSoname)
            soname = value;
        else if (tag == kFlags1)
            info.pie_flag = (value & kFlag1Pie) != 0;
    }
    // DT_STRTAB is an address: find the file offset through the PT_LOAD that holds it.
    std::uint64_t strings = ~0ull;
    for (const Load &load : loads)
        if (strtab >= load.vaddr && strtab - load.vaddr < load.filesz)
            strings = load.offset + (strtab - load.vaddr);
    if (strings == ~0ull)
    {
        if (!needed.empty())
        {
            error = "Stringtabelle nicht gefunden";
            return std::nullopt;
        }
        return info;
    }
    const auto name_at = [&](std::uint64_t offset) {
        return strsz && offset >= strsz ? std::string() : file.text(strings + offset, 1024);
    };
    for (std::uint64_t offset : needed)
        if (std::string name = name_at(offset); !name.empty())
            info.needed.push_back(name);
    const std::uint64_t search = runpath != ~0ull ? runpath : rpath;
    if (search != ~0ull)
        for (const std::string &entry : split(name_at(search), ':'))
            if (!entry.empty())
                info.runpath.push_back(entry);
    if (soname != ~0ull)
        info.soname = name_at(soname);
    return info;
}

Provided provided_by_build()
{
    Provided p;
#ifdef AKENO_WITH_LINUX
    p.loader = true;
#endif
#ifdef AKENO_LINUX_SDL2
    p.sdl2 = true;
#endif
#ifdef AKENO_LINUX_GL
    p.gl = true;
#endif
#ifdef AKENO_LINUX_CXX_DIR
    p.cxx = p.loader && fs::is_file(fs::join(AKENO_LINUX_CXX_DIR, "libstdc++.so.6")) &&
            fs::is_file(fs::join(AKENO_LINUX_CXX_DIR, "libgcc_s.so.1"));
#endif
    return p;
}

const char *verdict_label(Verdict verdict)
{
    switch (verdict)
    {
    case Verdict::Ready:
        return "Alle Bibliotheken vorhanden (experimentell)";
    case Verdict::Experimental:
        return "Experimentell";
    case Verdict::Unsupported:
        break;
    }
    return "Nicht unterstützt";
}

Check check_program(const std::string &program, const std::string &game_root, const Provided &provided)
{
    Check check;
    check.program = program;
    const std::string root = normalize(game_root);
    std::string error;
    const auto info = read_elf(program, error);
    if (!info)
        check.problems.push_back("Kein lesbares Linux-Programm: " + error);
    else if (!info->x86_64)
        check.problems.push_back("Kein 64-Bit-x86-Programm (32-Bit- und ARM-Programme kann die Runtime nicht laden)");
    else if (info->type == kExec)
        check.problems.push_back("Das Programm ist nicht positionsunabhängig (kein PIE): die Runtime lädt nur PIE-Programme, "
                                 "die feste Adresse ist auf der PS5 belegt");
    else if (info->type != kDyn)
        check.problems.push_back("Unbekannter ELF-Typ");
    else if (!info->dynamic || (!info->interpreter && info->pie_flag))
        check.problems.push_back("Statisch gelinkt: das Programm ruft den Linux-Kernel direkt auf, das kann die Runtime nicht abfangen");
    else if (!info->interpreter)
        check.problems.push_back("Das ist eine Bibliothek, kein startbares Programm");
    else if (info->interpreter_path.find("ld-linux-x86-64") == std::string::npos)
        check.problems.push_back("Nicht für glibc gebaut (Lader " + info->interpreter_path + "), die Runtime bildet glibc nach");
    else if (info->tls)
        check.problems.push_back("Das Programm hat eigene Thread-lokale Variablen (PT_TLS); die Runtime erlaubt sie nur in Bibliotheken");
    if (!check.problems.empty())
    {
        check.summary = check.problems.front();
        return check;
    }

    // Libraries, breadth first: the program's, then those of each bundled library.
    struct Pending
    {
        std::string name, needed_by, origin;
        std::vector<std::string> runpath;
    };
    std::vector<Pending> queue;
    for (const std::string &name : info->needed)
        queue.push_back({name, fs::leaf(program), fs::parent(program), info->runpath});
    std::set<std::string> seen;
    const auto add_dir = [&](const std::string &dir) {
        const std::string relative = dir == root ? "." : dir.substr(root.size() + 1);
        if (std::find(check.library_dirs.begin(), check.library_dirs.end(), relative) == check.library_dirs.end())
            check.library_dirs.push_back(relative);
    };
    for (std::size_t i = 0; i < queue.size() && i < 256; ++i)
    {
        const Pending item = queue[i];
        if (!seen.insert(item.name).second)
            continue;
        Library library;
        library.name = item.name;
        library.needed_by = item.needed_by;
        for (const Known &known : kKnown)
            if (starts(item.name, known.prefix))
            {
                const bool available = known.source == Source::Runtime ? provided.loader
                                       : known.needs == 0          ? provided.loader
                                       : known.needs == 1          ? provided.sdl2
                                                                   : provided.gl;
                if (available)
                {
                    library.source = known.source;
                    library.note = known.what;
                }
                break;
            }
        if (library.source == Source::Missing && item.name.find('/') == std::string::npos)
        {
            // A file the game ships: RUNPATH entries ($ORIGIN = the folder of the file that needs it), then the usual folders.
            std::vector<std::string> dirs;
            for (const std::string &entry : item.runpath)
                dirs.push_back(normalize(origin_expand(entry, item.origin)));
            for (const char *dir : {"", "/lib", "/lib64", "/x86_64", "/lib/x86_64-linux-gnu", "/bin"})
                dirs.push_back(normalize(root + dir));
            dirs.push_back(normalize(fs::parent(program)));
            for (const std::string &dir : dirs)
            {
                if (dir.empty() || !inside(dir, root))
                    continue;
                const std::string candidate = fs::join(dir, item.name);
                std::string library_error;
                const auto found = fs::is_file(candidate) ? read_elf(candidate, library_error) : std::nullopt;
                if (!found || !found->x86_64 || found->type != kDyn)
                    continue;
                library.source = Source::Bundled;
                library.path = candidate;
                add_dir(dir);
                if (found->tls)
                    library.note = "eigene Thread-lokale Variablen (nur general-dynamic wird unterstützt)";
                for (const std::string &name : found->needed)
                    queue.push_back({name, item.name, dir, found->runpath});
                break;
            }
        }
        if (library.source == Source::Missing && provided.cxx && (item.name == "libstdc++.so.6" || item.name == "libgcc_s.so.1"))
        {
            library.source = Source::Runtime; // not bundled: the copy Akeno ships (GCC runtime, the guest's /lib)
            library.note = "C++-Laufzeit aus Akenos Titel";
        }
        if (library.source == Source::Missing)
        {
            const char *reason = blocking_reason(item.name);
            library.blocking = reason != nullptr;
            library.note = reason ? reason : desktop_note(item.name);
        }
        check.libraries.push_back(std::move(library));
    }

    std::vector<std::string> blocking, missing;
    for (const Library &library : check.libraries)
        if (library.source == Source::Missing)
        {
            (library.blocking ? blocking : missing).push_back(library.name);
            check.problems.push_back(library.name + " (für " + library.needed_by + "): " + library.note);
        }
    std::stable_partition(check.problems.begin(), check.problems.end(), [&](const std::string &problem) {
        for (const std::string &name : blocking)
            if (starts(problem, name.c_str()))
                return true;
        return false;
    });
    if (!blocking.empty())
    {
        check.verdict = Verdict::Unsupported;
        check.summary = "Nicht unterstützt: " + check.problems.front();
    }
    else if (!missing.empty())
    {
        check.verdict = Verdict::Experimental;
        std::string names;
        for (const std::string &name : missing)
            names += (names.empty() ? "" : ", ") + name;
        check.summary = "Experimentell: es fehlen " + names + " (Aufrufe dorthin werden abgelehnt)";
    }
    else
    {
        check.verdict = Verdict::Ready;
        check.summary = "Alle " + std::to_string(check.libraries.size()) +
                        " Bibliotheken vorhanden – experimentell, auf der PS5 ungetestet";
    }
    return check;
}

std::string find_program(const std::string &folder)
{
    std::string best;
    int best_score = -1;
    std::uint64_t best_size = 0;
    const auto visit = [&](const std::string &dir, int depth, const auto &self) -> void {
        for (const fs::Entry &entry : fs::list(dir))
        {
            if (entry.name.empty() || entry.name[0] == '.' || entry.name == "__MACOSX")
                continue;
            const std::string path = fs::join(dir, entry.name);
            if (entry.directory)
            {
                if (depth < 2)
                    self(path, depth + 1, self);
                continue;
            }
            const std::string name = lower(entry.name);
            if (ends_with(name, ".so") || name.find(".so.") != std::string::npos)
                continue;
            std::string error;
            const auto info = read_elf(path, error);
            if (!info || !info->x86_64 || !info->interpreter || (info->type != kDyn && info->type != kExec))
                continue;
            const int score = (ends_with(name, ".x86_64") || ends_with(name, ".x64") ? 3 : name.find('.') == std::string::npos ? 2 : 1) +
                              (depth == 0 ? 1 : 0);
            const std::uint64_t size = fs::file_size(path).value_or(0);
            if (score > best_score || (score == best_score && size > best_size))
            {
                best = path;
                best_score = score;
                best_size = size;
            }
        }
    };
    visit(folder, 0, visit);
    return best;
}

} // namespace akeno::linuxelf
