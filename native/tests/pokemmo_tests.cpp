// Akeno Gaming Hub - host tests for the PokeMMO module: consent gate, the player's own client zip, ROM identification
// and import. No PokeMMO file and no ROM is used: the zip is built here, the "ROMs" are headers with a game code only.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "play/library.hpp"
#include "runtime/pokemmo.hpp"

#include "miniz.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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

static const std::string kBase = "/tmp/akeno-pokemmo-tests-" + std::to_string(::getpid());

// An NDS header: the game code at 0x0C. Only the 0xC0 header bytes, no game data.
static void fake_nds(const std::string &path, const char *code)
{
    std::string header(0x200, '\0');
    std::memcpy(&header[0x0C], code, 4);
    fs::write_atomic(path, header);
}

static void test_consent_gate()
{
    CHECK(!pokemmo::consent_given());
    // A source that must never be read without consent.
    struct Refuse final : pokemmo::RangeSource
    {
        bool touched = false;
        bool probe(std::uint64_t &, std::string &, std::string &error) override
        {
            touched = true;
            error = "x";
            return false;
        }
        bool read(std::uint64_t, std::uint64_t, const std::function<bool(std::string_view)> &, std::string &) override
        {
            touched = true;
            return false;
        }
    } source;
    std::string revision, error;
    const bool ok = pokemmo::install_client(source, pokemmo::kOfficialSource, [](const std::string &) {},
                                            [](std::uint64_t, std::uint64_t) { return true; }, revision, error);
    CHECK(!ok && !source.touched && error.find("Zustimmung") != std::string::npos);
    std::string why;
    CHECK(pokemmo::record_consent(why) && pokemmo::consent_given());
    CHECK(pokemmo::consent_text().find(pokemmo::kTermsUrl) != std::string::npos);
    pokemmo::withdraw_consent();
    CHECK(!pokemmo::consent_given());
}

static void test_own_zip()
{
    const std::string imports = fs::join(kBase, "imports");
    fs::make_dirs(imports);
    CHECK(pokemmo::find_client_zip({imports}).empty());
    const std::string zip = fs::join(imports, "PokeMMO-Client.zip");
    mz_zip_archive archive{};
    CHECK(mz_zip_writer_init_file(&archive, zip.c_str(), 0));
    const std::string revision = "31337\n", data = "daten";
    mz_zip_writer_add_mem(&archive, "revision.txt", revision.data(), revision.size(), MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_add_mem(&archive, "data/main.pak", data.data(), data.size(), MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_add_mem(&archive, "PokeMMO.exe", data.data(), data.size(), MZ_DEFAULT_COMPRESSION);
    mz_zip_writer_add_mem(&archive, pokemmo::kProgram, data.data(), data.size(), MZ_DEFAULT_COMPRESSION); // not an ELF
    mz_zip_writer_finalize_archive(&archive);
    mz_zip_writer_end(&archive);
    CHECK(pokemmo::find_client_zip({fs::join(kBase, "none"), imports}) == zip);

    const auto source = pokemmo::file_source(zip);
    pokemmo::Remote remote;
    std::string error;
    CHECK(pokemmo::check_client(*source, remote, error));
    if (!error.empty())
        std::fprintf(stderr, "  check_client: %s\n", error.c_str());
    CHECK(remote.revision.find("31337") != std::string::npos);
    bool windows = false, pak = false;
    for (const auto &entry : remote.entries)
        windows |= entry.name == "PokeMMO.exe", pak |= entry.name == "data/main.pak";
    CHECK(pak && !windows); // only what a Linux x86-64 system runs
    const std::string out = fs::join(kBase, "unpacked");
    fs::make_dirs(out);
    CHECK(pokemmo::download_client(*source, remote, out, [](std::uint64_t, std::uint64_t) { return true; }, error));
    const auto unpacked = fs::read_file(fs::join(out, "data/main.pak"));
    CHECK(unpacked && *unpacked == "daten");
    // The own zip needs no download consent, but it has no Linux binary: the ELF check refuses it.
    std::string revision_out;
    CHECK(!pokemmo::install_client(*source, pokemmo::kImportSource, [](const std::string &) {},
                                   [](std::uint64_t, std::uint64_t) { return true; }, revision_out, error));
    CHECK(error.find("Zustimmung") == std::string::npos);
}

static void test_roms()
{
    const std::string mine = fs::join(kBase, "mine");
    fs::make_dirs(mine);
    fake_nds(fs::join(mine, "schwarz.nds"), "IRBO");
    fake_nds(fs::join(mine, "schwarz2.nds"), "IREO");
    CHECK(pokemmo::identify_rom(fs::join(mine, "schwarz.nds")).game == pokemmo::BlackWhite);
    CHECK(pokemmo::identify_rom(fs::join(mine, "schwarz2.nds")).game == -1);
    CHECK(!pokemmo::scan_roms({pokemmo::roms_dir()}).ready());
    const pokemmo::ImportResult first = pokemmo::import_roms({mine}, pokemmo::roms_dir());
    CHECK(first.copied == 1 && first.failed == 0);
    CHECK(pokemmo::scan_roms({pokemmo::roms_dir()}).ready());
    CHECK(fs::is_file(fs::join(mine, "schwarz.nds"))); // the player's file stays
    const pokemmo::ImportResult again = pokemmo::import_roms({mine}, pokemmo::roms_dir());
    CHECK(again.copied == 0 && again.present >= 1);
}

int main()
{
    fs::remove_tree(kBase);
    fs::make_dirs(kBase);
    ::setenv("AKENO_DATA_DIR", fs::join(kBase, "data").c_str(), 1);
    fs::make_dirs(fs::join(kBase, "data"));
    test_consent_gate();
    test_own_zip();
    test_roms();
    fs::remove_tree(kBase);
    std::printf("pokemmo: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
