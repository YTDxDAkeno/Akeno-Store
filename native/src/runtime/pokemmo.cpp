// Akeno Gaming Hub - PokeMMO in Akeno's Linux runtime (see pokemmo.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The client fetch follows PokeMMO Prospero's loader/src/updater.c and the ROM check its loader/src/roms.c (commit aa3ff9c,
// GPL-3.0-or-later, PokeMMO-Prospero contributors), rewritten in C++ for Akeno.
#include "runtime/pokemmo.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "runtime/linux_elf.hpp"

#include "miniz.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>

namespace akeno::pokemmo
{

std::string game_dir() { return fs::join(library_dir(kLibraryId), "game"); }
std::string roms_dir() { return fs::join(library_dir(kLibraryId), "roms"); }
std::string config_dir() { return fs::join(library_dir(kLibraryId), "saves"); }
namespace
{
std::string consent_file() { return fs::join(library_dir(kLibraryId), "consent.txt"); }
} // namespace

bool consent_given()
{
    const auto text = fs::read_file(consent_file(), 4096);
    return text && text->find(kTermsUrl) != std::string::npos;
}

bool record_consent(std::string &error)
{
    const std::string dir = library_dir(kLibraryId);
    if (!fs::make_dirs(dir) ||
        !fs::write_atomic(consent_file(), "Zugestimmt (" + std::to_string(static_cast<long long>(std::time(nullptr))) +
                                            "): offizieller Client von " + std::string(kClientUrl) +
                                            ", Bedingungen " + kTermsUrl + "\n"))
    {
        error = "Kein Schreibzugriff auf " + dir;
        return false;
    }
    return true;
}

void withdraw_consent() { fs::remove_tree(consent_file()); }

std::string consent_text()
{
    return std::string("Akeno lädt den offiziellen, unveränderten PokeMMO-Client direkt von PokeMMO (") + kClientUrl +
           ", nur die Linux-x64-Teile, ca. 93 MB) und startet ihn in seiner Linux-Runtime. PokeMMO ist ein Dienst des "
           "PokeMMO-Teams; Akeno ist nicht mit PokeMMO verbunden. Für das Spielen brauchst du ein PokeMMO-Konto und musst "
           "die Nutzungsbedingungen (" + kTermsUrl + ") beim Anmelden im Client annehmen. Akeno umgeht nichts: der Client "
           "spricht nur mit PokeMMOs eigenen Servern. ROMs liefert Akeno nicht – du importierst deine eigenen.\n"
           "Willst du die Bedingungen lieber erst lesen oder den Client selbst laden: " + kDownloadsUrl +
           " (die ZIP-Datei in einen Importordner legen).";
}

namespace
{
class FileSource final : public RangeSource
{
  public:
    explicit FileSource(std::string path) : path_(std::move(path)) {}
    bool probe(std::uint64_t &length, std::string &etag, std::string &error) override
    {
        const auto size = fs::file_size(path_);
        if (!size)
        {
            error = path_ + " ist nicht lesbar";
            return false;
        }
        length = *size;
        etag = "datei:" + std::to_string(*size);
        return true;
    }
    bool read(std::uint64_t start, std::uint64_t end, const std::function<bool(std::string_view)> &sink,
              std::string &error) override
    {
        const int fd = ::open(path_.c_str(), O_RDONLY);
        if (fd < 0)
        {
            error = path_ + " ist nicht lesbar";
            return false;
        }
        std::string buffer(256 * 1024, '\0');
        bool ok = true;
        for (std::uint64_t at = start; at <= end && ok;)
        {
            const std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), end - at + 1));
            const ssize_t got = ::pread(fd, buffer.data(), want, static_cast<off_t>(at));
            if (got <= 0)
            {
                error = path_ + ": Lesefehler";
                ok = false;
                break;
            }
            ok = sink(std::string_view(buffer.data(), static_cast<std::size_t>(got)));
            at += static_cast<std::uint64_t>(got);
        }
        ::close(fd);
        return ok;
    }

  private:
    std::string path_;
};
} // namespace

std::unique_ptr<RangeSource> file_source(const std::string &zip) { return std::make_unique<FileSource>(zip); }

std::string find_client_zip(const std::vector<std::string> &folders)
{
    for (const std::string &folder : folders)
    {
        const std::string candidate = fs::join(folder, "PokeMMO-Client.zip");
        if (fs::is_file(candidate))
            return candidate;
    }
    return {};
}

std::vector<std::string> client_options() { return {"-XX:MaxHeapSize=640m", "-XX:MaxNewSize=128m"}; }

// ---------------------------------------------------------------------------------------------------------------------------
// ROMs

namespace
{
const char *const kNames[kGames] = {"Schwarz / Weiß", "Feuerrot", "Smaragd", "Platin", "HeartGold / SoulSilver"};
struct KnownRom
{
    const char *prefix; // first three letters of the game code
    int game;
    const char *what;
};
const KnownRom kRoms[] = {
    {"IRB", BlackWhite, "Pokémon Schwarz"},
    {"IRA", BlackWhite, "Pokémon Weiß"},
    {"BPR", FireRed, "Pokémon Feuerrot"},
    {"BPE", Emerald, "Pokémon Smaragd"},
    {"CPU", Platinum, "Pokémon Platin"},
    {"IPK", HeartGoldSoulSilver, "Pokémon HeartGold"},
    {"IPG", HeartGoldSoulSilver, "Pokémon SoulSilver"},
    {"IRE", -1, "Schwarz 2: PokeMMO nutzt Schwarz/Weiß 1"},
    {"IRD", -1, "Weiß 2: PokeMMO nutzt Schwarz/Weiß 1"},
    {"BPG", -1, "Blattgrün: PokeMMO nutzt Feuerrot"},
    {"AXV", -1, "Rubin: PokeMMO nutzt Smaragd"},
    {"AXP", -1, "Saphir: PokeMMO nutzt Smaragd"},
    {"ADA", -1, "Diamant: PokeMMO nutzt Platin"},
    {"APA", -1, "Perl: PokeMMO nutzt Platin"},
};
const char *region(char letter)
{
    switch (letter)
    {
    case 'E': return "USA";
    case 'P': return "Europa";
    case 'O': return "USA/Europa";
    case 'J': return "Japan";
    case 'D': return "Deutschland";
    case 'F': return "Frankreich";
    case 'I': return "Italien";
    case 'S': return "Spanien";
    case 'K': return "Korea";
    default: return "andere Region";
    }
}
bool rom_file(const std::string &name)
{
    const std::string low = lower(name);
    return ends_with(low, ".nds") || ends_with(low, ".gba") || ends_with(low, ".zip") || ends_with(low, ".7z") ||
           ends_with(low, ".rar");
}
} // namespace

const char *game_name(int game) { return game >= 0 && game < kGames ? kNames[game] : "?"; }
bool game_required(int game) { return game == BlackWhite; }

Rom identify_rom(const std::string &path)
{
    Rom rom;
    rom.path = path;
    const std::string low = lower(fs::leaf(path));
    if (ends_with(low, ".zip") || ends_with(low, ".7z") || ends_with(low, ".rar"))
    {
        rom.note = "gepackt: erst die .nds/.gba-Datei auspacken";
        return rom;
    }
    unsigned char header[0xC0];
    const int fd = ::open(path.c_str(), O_RDONLY);
    const ssize_t got = fd >= 0 ? ::read(fd, header, sizeof header) : -1;
    if (fd >= 0)
        ::close(fd);
    if (got != static_cast<ssize_t>(sizeof header))
    {
        rom.note = fd < 0 ? "nicht lesbar" : "zu klein für ein Spiel";
        return rom;
    }
    const bool gba = header[0xB2] == 0x96 && !ends_with(low, ".nds");
    const unsigned char *code = gba ? header + 0xAC : header + 0x0C;
    for (int i = 0; i < 4; ++i)
        if (!((code[i] >= 'A' && code[i] <= 'Z') || (code[i] >= '0' && code[i] <= '9')))
        {
            rom.note = "kein GBA- oder DS-Spiel";
            return rom;
        }
    rom.code.assign(reinterpret_cast<const char *>(code), 4);
    rom.version = gba ? header[0xBC] : header[0x1E];
    for (const KnownRom &known : kRoms)
        if (rom.code.compare(0, 3, known.prefix) == 0)
        {
            rom.game = known.game;
            rom.note = known.game >= 0 ? std::string(known.what) + ", " + region(rom.code[3]) + " (" + rom.code + " v" +
                                             std::to_string(rom.version) + ")"
                                       : std::string(known.what) + " (" + rom.code + ")";
            return rom;
        }
    rom.note = rom.code + ": kein Spiel, das PokeMMO nutzt";
    return rom;
}

RomScan::RomScan() { std::fill(std::begin(found), std::end(found), -1); }
int RomScan::count() const
{
    int n = 0;
    for (int index : found)
        n += index >= 0;
    return n;
}

RomScan scan_roms(const std::vector<std::string> &folders)
{
    RomScan scan;
    const auto visit = [&](const std::string &folder, int depth, const auto &self) -> void {
        for (const fs::Entry &entry : fs::list(folder))
        {
            if (entry.name.empty() || entry.name[0] == '.' || scan.files.size() >= 200)
                continue;
            const std::string path = fs::join(folder, entry.name);
            if (entry.directory)
            {
                if (depth < 1)
                    self(path, depth + 1, self);
                continue;
            }
            if (!rom_file(entry.name))
                continue;
            scan.files.push_back(identify_rom(path));
            const Rom &rom = scan.files.back();
            if (rom.game >= 0 && scan.found[rom.game] < 0)
                scan.found[rom.game] = static_cast<int>(scan.files.size() - 1);
        }
    };
    for (const std::string &folder : folders)
        visit(folder, 0, visit);
    return scan;
}

namespace
{
bool copy_file(const std::string &from, const std::string &to)
{
#ifndef __PROSPERO__ // the PS5 libc has no link(): the title copies
    if (::link(from.c_str(), to.c_str()) == 0) // same file system: no second copy of a 512 MB ROM
        return true;
#endif
    const std::string part = to + ".part";
    const int in = ::open(from.c_str(), O_RDONLY);
    const int out = in >= 0 ? ::open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666) : -1;
    bool ok = in >= 0 && out >= 0;
    static char buffer[1 << 20];
    while (ok)
    {
        const ssize_t got = ::read(in, buffer, sizeof buffer);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
        {
            ok = got == 0;
            break;
        }
        for (ssize_t done = 0; ok && done < got;)
        {
            const ssize_t wrote = ::write(out, buffer + done, static_cast<std::size_t>(got - done));
            if (wrote < 0 && errno == EINTR)
                continue;
            ok = wrote > 0;
            done += wrote > 0 ? wrote : 0;
        }
    }
    if (in >= 0)
        ::close(in);
    if (out >= 0 && ::close(out) != 0)
        ok = false;
    if (ok)
        ok = fs::rename(part, to);
    if (!ok)
        fs::remove_tree(part);
    return ok;
}
} // namespace

ImportResult import_roms(const std::vector<std::string> &sources, const std::string &target)
{
    ImportResult result;
    fs::make_dirs(target);
    const RomScan have = scan_roms({target});
    std::vector<std::string> folders;
    for (const std::string &source : sources)
        if (source != target)
            folders.push_back(source);
    const RomScan offered = scan_roms(folders);
    for (int game = 0; game < kGames; ++game)
    {
        const std::string name = game_name(game);
        if (have.found[game] >= 0)
        {
            ++result.present;
            result.lines.push_back(name + ": schon da (" + have.files[have.found[game]].note + ")");
            continue;
        }
        if (offered.found[game] < 0)
        {
            result.lines.push_back(name + (game_required(game) ? ": fehlt (nötig)" : ": fehlt (optional)"));
            continue;
        }
        const Rom &rom = offered.files[offered.found[game]];
        const std::string destination = fs::join(target, fs::leaf(rom.path));
        if (!fs::exists(destination) && copy_file(rom.path, destination))
        {
            ++result.copied;
            result.lines.push_back(name + ": übernommen (" + rom.note + ")");
        }
        else
        {
            ++result.failed;
            result.lines.push_back(name + ": konnte nicht kopiert werden (" + fs::leaf(rom.path) + ")");
        }
    }
    return result;
}

std::string play_blocker(const GameProfile &profile, bool gl_available)
{
    const std::string program = fs::join(profile.folder, profile.program.empty() ? kProgram : profile.program);
    if (!fs::is_file(program))
        return "Der PokeMMO-Client fehlt. Richte ihn unter Runtimes → Linux → „PokeMMO einrichten“ ein.";
    const linuxelf::Check check = linuxelf::check_program(program, profile.folder, linuxelf::provided_by_build());
    if (check.verdict == linuxelf::Verdict::Unsupported)
        return "Der PokeMMO-Client passt nicht zur Linux-Runtime: " + check.summary;
    if (!scan_roms({roms_dir()}).ready())
        return "Pokémon Schwarz oder Weiß fehlt. Kopiere deine eigene ROM-Datei (.nds) in einen Importordner und wähle unter „PokeMMO einrichten“ "
               "„Eigene ROMs importieren“.";
    if (!gl_available)
        return "PokeMMO braucht OpenGL. ps5-opengl ist in diesem Akeno-Build noch nicht eingebunden; Client und ROMs sind "
               "bereit.";
    return {};
}

GameProfile make_profile(const std::string &revision, const std::string &source_id)
{
    GameProfile profile;
    if (const auto existing = read_profile(kLibraryId))
        profile = *existing; // keeps last_played
    profile.id = kLibraryId;
    profile.title = "PokeMMO";
    profile.developer = "PokeMMO-Team · offizieller Linux-Client in Akeno";
    profile.engine = "pokemmo";
    profile.runtime = "linux";
    profile.folder = game_dir();
    profile.program = kProgram;
    profile.saves = config_dir();
    profile.source = source_id;
    profile.version = revision.empty() ? "" : "Client " + revision;
    profile.owned_files = true;
    profile.installed = platform::unix_time();
    return profile;
}

// ---------------------------------------------------------------------------------------------------------------------------
// Client download (updater.c in C++)

namespace
{
constexpr std::uint64_t kRunGap = 4u << 20;   // entries closer than this share one request
constexpr std::uint64_t kEntrySlack = 1024;   // a local header's extra field may differ from the central directory's
constexpr int kAttempts = 6;                  // per entry; a request that makes progress does not count

std::uint16_t le16(const unsigned char *p) { return static_cast<std::uint16_t>(p[0] | p[1] << 8); }
std::uint32_t le32(const unsigned char *p)
{
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

bool fetch(RangeSource &source, std::uint64_t start, std::uint64_t end, std::string &out, std::string &error)
{
    out.clear();
    if (!source.read(start, end, [&](std::string_view chunk) {
            out.append(chunk.data(), std::min<std::size_t>(chunk.size(), end - start + 1 - out.size()));
            return out.size() < end - start + 1;
        }, error) && out.size() != end - start + 1)
        return false;
    if (out.size() != end - start + 1)
    {
        error = "Die Verbindung brach beim Lesen des Client-Verzeichnisses ab";
        return false;
    }
    return true;
}

std::uint64_t entry_end(const Remote &remote, const Entry &e)
{
    const std::uint64_t end = static_cast<std::uint64_t>(e.offset) + 30u + e.name_length + e.extra_length + e.compressed + kEntrySlack;
    return std::min(end, remote.length - 1);
}
std::size_t run_end(const Remote &remote, std::size_t first)
{
    std::size_t last = first;
    while (last + 1 < remote.entries.size() && remote.entries[last + 1].offset <= entry_end(remote, remote.entries[last]) + kRunGap)
        ++last;
    return last;
}

// One entry being unpacked; survives a dropped connection (the next request starts where its data stopped).
struct Unpack
{
    const Entry *e = nullptr;
    enum Phase
    {
        Seek,
        Header,
        Data,
        Done
    } phase = Seek;
    std::string header;
    std::uint64_t data_start = 0;
    std::uint32_t left = 0, crc = 0, produced = 0;
    mz_stream z{};
    bool z_open = false, z_end = false;
    int out = -1;
    std::string memory; // revision.txt is read into memory
    bool to_memory = false;

    std::uint64_t resume_at() const
    {
        return phase == Data ? data_start + (e->compressed - left) : e->offset;
    }
    void reset_header()
    {
        if (phase != Data && phase != Done)
        {
            phase = Seek;
            header.clear();
        }
    }
    ~Unpack()
    {
        if (z_open)
            mz_inflateEnd(&z);
        if (out >= 0)
            ::close(out);
    }
};

enum class Step
{
    More,  // needs more bytes
    Done,  // finished and checked
    Error, // bad data or disk
};

bool emit(Unpack &u, const unsigned char *data, std::size_t size, std::string &error)
{
    if (!size)
        return true;
    u.crc = static_cast<std::uint32_t>(mz_crc32(u.crc, data, size));
    u.produced += static_cast<std::uint32_t>(size);
    if (u.produced > u.e->size)
    {
        error = u.e->name + ": mehr Daten als angegeben";
        return false;
    }
    if (u.to_memory)
    {
        u.memory.append(reinterpret_cast<const char *>(data), size);
        return true;
    }
    for (std::size_t done = 0; done < size;)
    {
        const ssize_t wrote = ::write(u.out, data + done, size - done);
        if (wrote <= 0)
        {
            error = u.e->name + ": Schreiben fehlgeschlagen (Speicher voll?)";
            return false;
        }
        done += static_cast<std::size_t>(wrote);
    }
    return true;
}

// Feeds bytes that start at zip offset `position` into the entry.
Step feed(Unpack &u, std::uint64_t &position, const unsigned char *&data, std::size_t &size, std::string &error)
{
    const Entry &e = *u.e;
    while (size)
    {
        if (u.phase == Unpack::Seek)
        {
            if (position > e.offset)
            {
                error = e.name + ": Daten in falscher Reihenfolge";
                return Step::Error;
            }
            const std::size_t skip = static_cast<std::size_t>(std::min<std::uint64_t>(size, e.offset - position));
            data += skip, size -= skip, position += skip;
            if (position == e.offset)
                u.phase = Unpack::Header;
            continue;
        }
        if (u.phase == Unpack::Header)
        {
            std::size_t need = 30;
            if (u.header.size() >= 30)
                need = 30u + le16(reinterpret_cast<const unsigned char *>(u.header.data()) + 26) +
                       le16(reinterpret_cast<const unsigned char *>(u.header.data()) + 28);
            const std::size_t take = std::min(size, need - u.header.size());
            u.header.append(reinterpret_cast<const char *>(data), take);
            data += take, size -= take, position += take;
            if (u.header.size() == 30 && le32(reinterpret_cast<const unsigned char *>(u.header.data())) != 0x04034b50u)
            {
                error = e.name + ": kein lokaler Kopf, wo das Verzeichnis ihn nennt";
                return Step::Error;
            }
            if (u.header.size() >= 30) // the name and extra lengths are known only once the fixed 30 bytes are in
                need = 30u + le16(reinterpret_cast<const unsigned char *>(u.header.data()) + 26) +
                       le16(reinterpret_cast<const unsigned char *>(u.header.data()) + 28);
            if (u.header.size() >= 30 && u.header.size() == need)
            {
                u.data_start = e.offset + need;
                u.phase = Unpack::Data;
            }
            continue;
        }
        if (u.phase != Unpack::Data)
            return Step::Done;
        const std::size_t take = std::min<std::size_t>(size, u.left);
        if (e.method == 0)
        {
            if (!emit(u, data, take, error))
                return Step::Error;
        }
        else
        {
            static unsigned char output[256 * 1024];
            u.z.next_in = data;
            u.z.avail_in = static_cast<unsigned>(take);
            while (u.z.avail_in && !u.z_end)
            {
                u.z.next_out = output;
                u.z.avail_out = sizeof output;
                const int status = mz_inflate(&u.z, MZ_NO_FLUSH);
                if (status != MZ_OK && status != MZ_STREAM_END && status != MZ_BUF_ERROR)
                {
                    error = e.name + ": beschädigte Daten";
                    return Step::Error;
                }
                if (!emit(u, output, sizeof output - u.z.avail_out, error))
                    return Step::Error;
                u.z_end = status == MZ_STREAM_END;
                if (status == MZ_BUF_ERROR && u.z.avail_out)
                    break;
            }
            while (!u.z_end && u.z.avail_in == 0 && take == u.left) // flush what zlib still holds at the end
            {
                u.z.next_out = output;
                u.z.avail_out = sizeof output;
                const int status = mz_inflate(&u.z, MZ_FINISH);
                if (!emit(u, output, sizeof output - u.z.avail_out, error))
                    return Step::Error;
                u.z_end = status == MZ_STREAM_END;
                if (status != MZ_OK && status != MZ_STREAM_END)
                    break;
            }
        }
        data += take, size -= take, position += take;
        u.left -= static_cast<std::uint32_t>(take);
        if (!u.left)
            break;
    }
    if (u.phase == Unpack::Data && !u.left)
    {
        if ((e.method == 8 && !u.z_end && e.size) || u.crc != e.crc || u.produced != e.size)
        {
            error = e.name + ": Prüfsumme stimmt nicht (CRC-32)";
            return Step::Error;
        }
        u.phase = Unpack::Done;
        return Step::Done;
    }
    return Step::More;
}

bool begin(Unpack &u, const Entry &e, const std::string &folder, std::string &error)
{
    u.e = &e;
    u.phase = Unpack::Seek;
    u.left = e.compressed;
    u.crc = static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, nullptr, 0));
    u.produced = 0;
    if (e.method == 8)
    {
        std::memset(&u.z, 0, sizeof u.z);
        if (mz_inflateInit2(&u.z, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK)
        {
            error = "zlib";
            return false;
        }
        u.z_open = true;
    }
    if (u.to_memory)
        return true;
    const std::string path = fs::join(folder, e.name);
    fs::make_dirs(fs::parent(path));
    u.out = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, e.executable ? 0777 : 0666);
    if (u.out < 0)
    {
        error = "Kann " + path + " nicht schreiben";
        return false;
    }
    return true;
}

// Reads entries [first, last] (one run) through `source`, resuming within the run after a dropped connection.
bool unpack_run(RangeSource &source, const Remote &remote, std::size_t first, std::size_t last, const std::string &folder,
                bool to_memory, std::string *memory, std::uint64_t &done, const Progress &progress, std::string &error)
{
    const std::uint64_t end = entry_end(remote, remote.entries[last]);
    for (std::size_t index = first; index <= last; ++index)
    {
        Unpack u;
        u.to_memory = to_memory;
        if (!begin(u, remote.entries[index], folder, error))
            return false;
        for (int attempts = 0;;)
        {
            const std::uint64_t start = u.resume_at();
            std::uint64_t position = start;
            Step step = Step::More;
            std::string read_error;
            source.read(start, end, [&](std::string_view chunk) {
                const unsigned char *data = reinterpret_cast<const unsigned char *>(chunk.data());
                std::size_t size = chunk.size();
                const std::uint64_t before = position;
                step = feed(u, position, data, size, error);
                done += position - before;
                if (progress && !progress(done, remote.download_bytes))
                {
                    error = "Abgebrochen";
                    step = Step::Error;
                }
                return step == Step::More;
            }, read_error);
            if (step == Step::Done)
                break;
            if (step == Step::Error)
                return false;
            u.reset_header();
            if (u.resume_at() == start && ++attempts >= kAttempts) // no progress: give up
            {
                error = "Die Verbindung zu PokeMMO brach immer wieder ab" + (read_error.empty() ? "" : " (" + read_error + ")");
                return false;
            }
            platform::log("[pokemmo] %s: connection lost at %llu, resuming", remote.entries[index].name.c_str(),
                          static_cast<unsigned long long>(position));
        }
        if (memory)
            *memory = u.memory;
    }
    return true;
}
} // namespace

bool wanted_entry(const std::string &name)
{
    if (name.empty() || name.back() == '/' || name.front() == '/' || name.find("..") != std::string::npos ||
        name.find('\\') != std::string::npos)
        return false;
    if (starts_with(name, "bin/") && !starts_with(name, "bin/linux/x64/"))
        return false; // Windows, macOS and ARM binaries
    const std::string low = lower(name);
    for (const char *launcher : {".exe", ".sh", ".bat", ".command"})
        if (ends_with(low, launcher))
            return false;
    return !starts_with(name, "log/") && !starts_with(name, "roms/");
}

bool check_client(RangeSource &source, Remote &remote, std::string &error)
{
    remote = {};
    if (!source.probe(remote.length, remote.etag, error))
        return false;
    if (remote.length < 22)
    {
        error = "Der PokeMMO-Server nannte keine Größe des Clients";
        return false;
    }
    const std::uint64_t tail_size = std::min<std::uint64_t>(remote.length, 65557), tail_start = remote.length - tail_size;
    std::string tail;
    if (!fetch(source, tail_start, remote.length - 1, tail, error))
        return false;
    const unsigned char *t = reinterpret_cast<const unsigned char *>(tail.data());
    const unsigned char *eocd = nullptr;
    for (std::size_t i = tail_size - 22 + 1; i-- > 0;)
        if (le32(t + i) == 0x06054b50u)
        {
            eocd = t + i;
            break;
        }
    if (!eocd)
    {
        error = "Der Download ist keine ZIP-Datei";
        return false;
    }
    const unsigned total = le16(eocd + 10);
    const std::uint32_t cd_size = le32(eocd + 12), cd_offset = le32(eocd + 16);
    if (static_cast<std::uint64_t>(cd_offset) + cd_size > remote.length)
    {
        error = "Das Verzeichnis des Clients liegt außerhalb der Datei";
        return false;
    }
    std::string directory;
    if (cd_offset >= tail_start)
        directory = tail.substr(cd_offset - tail_start, cd_size);
    else if (!fetch(source, cd_offset, static_cast<std::uint64_t>(cd_offset) + cd_size - 1, directory, error))
        return false;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(directory.data()), *end = p + directory.size();
    for (unsigned i = 0; i < total; ++i)
    {
        if (p + 46 > end || le32(p) != 0x02014b50u)
        {
            error = "Das Verzeichnis des Clients ist beschädigt";
            return false;
        }
        const std::uint16_t name_length = le16(p + 28), extra_length = le16(p + 30), comment_length = le16(p + 32);
        if (p + 46 + name_length > end)
        {
            error = "Das Verzeichnis des Clients ist beschädigt";
            return false;
        }
        Entry e;
        e.name.assign(reinterpret_cast<const char *>(p) + 46, name_length);
        e.crc = le32(p + 16);
        e.compressed = le32(p + 20);
        e.size = le32(p + 24);
        e.offset = le32(p + 42);
        e.method = le16(p + 10);
        e.name_length = name_length;
        e.extra_length = extra_length;
        e.executable = ((le32(p + 38) >> 16) & 0111) != 0;
        if (e.compressed == 0xFFFFFFFFu || e.size == 0xFFFFFFFFu || e.offset == 0xFFFFFFFFu)
        {
            error = "Der Client braucht ZIP64, das wird nicht unterstützt";
            return false;
        }
        if (wanted_entry(e.name))
        {
            if (e.method != 0 && e.method != 8)
            {
                error = e.name + " nutzt die Kompression " + std::to_string(e.method);
                return false;
            }
            remote.entries.push_back(std::move(e));
        }
        p += 46 + name_length + extra_length + comment_length;
    }
    std::sort(remote.entries.begin(), remote.entries.end(), [](const Entry &a, const Entry &b) { return a.offset < b.offset; });
    const Entry *revision = nullptr, *binary = nullptr;
    std::size_t revision_index = 0;
    for (std::size_t i = 0; i < remote.entries.size(); ++i)
    {
        if (remote.entries[i].name == "revision.txt")
            revision = &remote.entries[i], revision_index = i;
        if (remote.entries[i].name == kProgram)
            binary = &remote.entries[i];
    }
    if (!revision || !binary || revision->size > 64)
    {
        error = "Der Download enthält keinen Linux-Client oder keine revision.txt";
        return false;
    }
    std::string text;
    std::uint64_t ignored = 0;
    if (!unpack_run(source, remote, revision_index, revision_index, "", true, &text, ignored, nullptr, error))
        return false;
    remote.revision = trim(text.substr(0, text.find_first_of("\r\n")));
    for (std::size_t first = 0; first < remote.entries.size();)
    {
        const std::size_t last = run_end(remote, first);
        remote.download_bytes += entry_end(remote, remote.entries[last]) - remote.entries[first].offset + 1;
        first = last + 1;
    }
    platform::log("[pokemmo] published client revision %s, %zu files, %llu bytes to download", remote.revision.c_str(),
                  remote.entries.size(), static_cast<unsigned long long>(remote.download_bytes));
    return true;
}

namespace
{
class HttpSource final : public RangeSource
{
  public:
    HttpSource(net::Client &http, std::string url, net::Cancel *cancel) : http_(http), url_(std::move(url)), cancel_(cancel) {}
    bool probe(std::uint64_t &length, std::string &etag, std::string &error) override
    {
        const net::Response response = http_.get(url_, 4096, cancel_, {{"Range", "bytes=0-0"}});
        if (!response.error.empty() || response.status != 206)
        {
            error = !response.error.empty() ? "PokeMMOs Download-Server ist nicht erreichbar: " + response.error
                                            : "PokeMMOs Download-Server antwortete mit HTTP " + std::to_string(response.status);
            return false;
        }
        const std::string range = response.header("content-range"); // "bytes 0-0/271486206"
        const std::size_t slash = range.rfind('/');
        length = slash == std::string::npos ? 0 : std::strtoull(range.c_str() + slash + 1, nullptr, 10);
        etag_ = etag = response.header("etag");
        return true;
    }
    bool read(std::uint64_t start, std::uint64_t end, const std::function<bool(std::string_view)> &sink,
              std::string &error) override
    {
        std::uint64_t position = 0;
        bool first = true, stopped = false;
        const net::Response response = http_.download(
            url_,
            [&](std::string_view chunk, std::uint64_t, int status) {
                if (first)
                {
                    first = false;
                    position = status == 206 ? start : 0; // 200: the whole file again, skip to `start`
                }
                if (position < start)
                {
                    const std::size_t skip = static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), start - position));
                    chunk.remove_prefix(skip);
                    position += skip;
                }
                if (chunk.empty())
                    return true;
                const std::size_t take = static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), end + 1 - position));
                position += take;
                if (!sink(chunk.substr(0, take)) || position > end)
                {
                    stopped = true;
                    return false;
                }
                return true;
            },
            cancel_, end + 2, start);
        if (!stopped && !response.error.empty())
        {
            error = response.error;
            return false;
        }
        if (!etag_.empty() && !response.header("etag").empty() && response.header("etag") != etag_)
        {
            error = "Der Client wurde während des Downloads auf dem Server ersetzt (bitte erneut versuchen)";
            return false;
        }
        return true;
    }

  private:
    net::Client &http_;
    std::string url_, etag_;
    net::Cancel *cancel_;
};
} // namespace

std::unique_ptr<RangeSource> http_source(net::Client &http, const std::string &url, net::Cancel *cancel)
{
    return std::make_unique<HttpSource>(http, url, cancel);
}

bool install_client(RangeSource &source, const std::string &source_id, const std::function<void(const std::string &)> &note,
                    const Progress &progress, std::string &revision, std::string &error)
{
    const std::string dir = library_dir(kLibraryId), record = fs::join(dir, "client-etag.txt");
    if (source_id != kImportSource && !consent_given())
    {
        error = "Der Download braucht deine Zustimmung (PokeMMO einrichten → Zustimmen).";
        return false;
    }
    note("PokeMMOs Client-Verzeichnis wird gelesen");
    Remote remote;
    if (!check_client(source, remote, error))
        return false;
    revision = remote.revision;
    fs::make_dirs(roms_dir());
    fs::make_dirs(config_dir());
    const auto known = fs::read_file(record, 4096);
    if (known && !remote.etag.empty() && trim(*known) == remote.etag && fs::is_file(fs::join(game_dir(), kProgram)))
    {
        note("Client " + revision + " ist aktuell");
        if (write_profile(make_profile(revision, source_id)))
            return true;
        error = "Das Startprofil kann nicht geschrieben werden";
        return false;
    }
    const std::string staging = fs::join(dir, "game.new"), previous = fs::join(dir, "game.previous");
    fs::remove_tree(staging);
    fs::remove_tree(previous);
    if (!fs::make_dirs(staging))
    {
        error = "Kein Schreibzugriff auf " + dir;
        return false;
    }
    note("Client " + revision + ": " + format_bytes(remote.download_bytes) + " (nur Linux-x64-Teile)");
    if (!download_client(source, remote, staging, progress, error))
    {
        fs::remove_tree(staging);
        return false;
    }
    note("Client wird geprüft");
    const linuxelf::Check check = linuxelf::check_program(fs::join(staging, kProgram), staging, linuxelf::provided_by_build());
    std::string elf_error;
    const auto info = linuxelf::read_elf(fs::join(staging, kProgram), elf_error);
    if (!info || !info->x86_64 || check.verdict == linuxelf::Verdict::Unsupported)
    {
        error = "Der heruntergeladene Client ist kein passendes Linux-x86-64-Programm: " + check.summary;
        fs::remove_tree(staging);
        return false;
    }
    const std::string current = game_dir();
    const bool replaced = fs::exists(current);
    if ((replaced && !fs::rename(current, previous)) || !fs::rename(staging, current))
    {
        if (replaced && !fs::exists(current))
            fs::rename(previous, current);
        error = "Der neue Client kann nicht aktiviert werden";
        return false;
    }
    fs::remove_tree(previous);
    fs::write_atomic(record, remote.etag + "\n");
    if (!write_profile(make_profile(revision, source_id)))
    {
        error = "Das Startprofil kann nicht geschrieben werden";
        return false;
    }
    note("PokeMMO-Client " + revision + " · eigene ROMs: „Eigene ROMs importieren“");
    return true;
}

bool download_client(RangeSource &source, const Remote &remote, const std::string &folder, const Progress &progress,
                     std::string &error)
{
    std::uint64_t done = 0;
    for (std::size_t first = 0; first < remote.entries.size();)
    {
        const std::size_t last = run_end(remote, first);
        if (!unpack_run(source, remote, first, last, folder, false, nullptr, done, progress, error))
            return false;
        first = last + 1;
    }
    return true;
}

} // namespace akeno::pokemmo
