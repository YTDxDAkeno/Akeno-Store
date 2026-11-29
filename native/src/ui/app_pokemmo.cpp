// Akeno Gaming Hub - "PokeMMO einrichten" (Runtimes → Linux): consent, the official client, the player's own ROMs.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The client comes from PokeMMO itself, and only after the player agreed here (pokemmo::consent_text); alternatively the
// player's own PokeMMO-Client.zip from an import folder. ROMs are only ever the player's files from the import folders.
// The download runs on its own thread; the menu shows its progress when it is opened again.
#include "ui/app.hpp"

#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "runtime/linux_elf.hpp"
#include "runtime/pokemmo.hpp"

#include <memory>
#include <mutex>
#include <thread>

namespace akeno::ui
{

namespace
{
struct ClientJob
{
    std::mutex lock;
    bool running = false, finished = false, ok = false, synced = true;
    std::string step, error, revision;
    std::uint64_t done = 0, total = 0;
    net::Cancel cancel;
};
ClientJob &client_job()
{
    static ClientJob job;
    return job;
}

std::string percent(std::uint64_t done, std::uint64_t total)
{
    return total ? std::to_string(static_cast<int>(done * 100 / total)) + " %" : "…";
}
} // namespace

void App::pokemmo_start_install(bool own_zip)
{
    ClientJob &job = client_job();
    std::string zip;
    if (own_zip)
    {
        zip = pokemmo::find_client_zip(platform::import_dirs());
        if (zip.empty())
        {
            toast("Keine PokeMMO-Client.zip", "Lege die Datei von " + std::string(pokemmo::kDownloadsUrl) +
                                                  " in einen Importordner", true);
            return;
        }
    }
    {
        std::lock_guard<std::mutex> hold(job.lock);
        if (job.running)
            return;
        job.running = true, job.finished = false, job.ok = false, job.synced = false;
        job.step = own_zip ? "Eigene ZIP wird gelesen" : "Verbindung zu PokeMMO";
        job.error.clear();
        job.done = job.total = 0;
        job.cancel.requested = false;
    }
    net::Client *http = http_.get();
    std::thread([&job, http, zip] {
        std::unique_ptr<pokemmo::RangeSource> source =
            zip.empty() ? pokemmo::http_source(*http, pokemmo::kClientUrl, &job.cancel) : pokemmo::file_source(zip);
        std::string revision, error;
        const bool ok = pokemmo::install_client(
            *source, zip.empty() ? pokemmo::kOfficialSource : pokemmo::kImportSource,
            [&job](const std::string &step) {
                std::lock_guard<std::mutex> hold(job.lock);
                job.step = step;
            },
            [&job](std::uint64_t done, std::uint64_t total) {
                std::lock_guard<std::mutex> hold(job.lock);
                job.done = done, job.total = total;
                return !job.cancel.requested.load();
            },
            revision, error);
        platform::log("[pokemmo] client install %s %s", ok ? "ok" : "failed", ok ? revision.c_str() : error.c_str());
        std::lock_guard<std::mutex> hold(job.lock);
        job.running = false, job.finished = true, job.ok = ok, job.revision = revision, job.error = error;
    }).detach();
    toast("PokeMMO", own_zip ? "Deine ZIP wird eingerichtet" : "Der offizielle Client wird geladen");
}

void App::pokemmo_menu()
{
    ClientJob &job = client_job();
    std::string text;
    bool running = false;
    {
        std::lock_guard<std::mutex> hold(job.lock);
        running = job.running;
        if (running)
            text += "Client: " + job.step + " (" + percent(job.done, job.total) + ")\n";
        else if (job.finished)
            text += job.ok ? "Client " + job.revision + " ist eingerichtet.\n" : "Client: " + job.error + "\n";
        if (job.finished && !job.synced)
        {
            job.synced = true;
            if (job.ok)
                sync_data(); // the PokeMMO profile now shows in the library (and can get its tile there)
        }
    }
    const bool client = fs::is_file(fs::join(pokemmo::game_dir(), pokemmo::kProgram));
    const pokemmo::RomScan roms = pokemmo::scan_roms({pokemmo::roms_dir()});
    if (!running)
        text += client ? "Client: vorhanden\n" : "Client: fehlt\n";
    text += "Zustimmung zum Download: " + std::string(pokemmo::consent_given() ? "erteilt" : "noch nicht") + "\n";
    text += "ROMs: ";
    for (int game = 0; game < pokemmo::kGames; ++game)
        text += std::string(game ? " · " : "") + pokemmo::game_name(game) + (roms.found[game] >= 0 ? " ✓" : " –") +
                (pokemmo::game_required(game) ? " (Pflicht)" : "");
    if (const auto profile = read_profile(pokemmo::kLibraryId))
    {
        const std::string blocker = pokemmo::play_blocker(*profile, linuxelf::provided_by_build().gl);
        text += "\n" + (blocker.empty() ? std::string("Startbereit: in der Bibliothek unter „PokeMMO“.") : "Noch nicht startbereit: " + blocker);
    }
    text += "\nOnline spielst du auf PokeMMOs offiziellen Servern, mit deinem Konto und nach PokeMMOs Regeln.";

    std::vector<MenuItem> items;
    if (running)
    {
        items.push_back({"Aktualisieren", [this] { pokemmo_menu(); }});
        items.push_back({"Download abbrechen", [this] {
                             client_job().cancel.requested = true;
                             pokemmo_menu();
                         }});
    }
    else if (!pokemmo::consent_given())
        items.push_back({"Zustimmen und Client laden", [this] {
                             std::vector<MenuItem> confirm;
                             confirm.push_back({"Abbrechen", [this] { pokemmo_menu(); }});
                             confirm.push_back({"Ich stimme zu – laden", [this] {
                                                    std::string error;
                                                    if (!pokemmo::record_consent(error))
                                                        toast("Nicht gespeichert", error, true);
                                                    else
                                                        pokemmo_start_install(false);
                                                    pokemmo_menu();
                                                }});
                             open_menu("PokeMMO-Client laden?", pokemmo::consent_text(), std::move(confirm));
                         }});
    else
        items.push_back({client ? "Client aktualisieren" : "Client laden", [this] {
                             pokemmo_start_install(false);
                             pokemmo_menu();
                         }});
    if (!running)
        items.push_back({"Eigene PokeMMO-Client.zip verwenden", [this] {
                             pokemmo_start_install(true);
                             pokemmo_menu();
                         }});
    items.push_back({"Eigene ROMs importieren", [this] {
                         const pokemmo::ImportResult result =
                             pokemmo::import_roms(platform::import_dirs(), pokemmo::roms_dir());
                         std::string lines;
                         for (const std::string &line : result.lines)
                             lines += line + "\n";
                         std::vector<MenuItem> back;
                         back.push_back({"Zurück", [this] { pokemmo_menu(); }});
                         open_menu("ROM-Import", lines + std::to_string(result.copied) + " kopiert, " +
                                                     std::to_string(result.present) + " schon da, " +
                                                     std::to_string(result.failed) +
                                                     " fehlgeschlagen.\nAkeno liest nur deine eigenen Dateien aus den "
                                                     "Importordnern und lädt nie ROMs.",
                                   std::move(back));
                     }});
    if (pokemmo::consent_given() && !running)
        items.push_back({"Zustimmung zurückziehen", [this] {
                             pokemmo::withdraw_consent();
                             toast("PokeMMO", "Vor dem nächsten Download fragt Akeno wieder");
                             pokemmo_menu();
                         }});
    items.push_back({"Schließen", [] {}});
    open_menu("PokeMMO einrichten", text, std::move(items));
}

} // namespace akeno::ui
