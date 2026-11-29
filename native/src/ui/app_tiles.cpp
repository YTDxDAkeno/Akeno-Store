// Akeno Gaming Hub - runtime switches and crash guard in the UI, home-screen tiles after installs,
// tile icons from the game's store cover, and own dumps for native ports (import profiles).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/app.hpp"

#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "play/guard.hpp"
#include "play/play.hpp"
#include "play/tiles.hpp"
#include "runtime/rom_import.hpp"

namespace akeno::ui
{

void App::guard_startup()
{
    // Said once after play mode ended badly (play/guard.hpp); the hub itself starts no runtime.
    if (const std::string notice = guard::take_notice(); !notice.empty())
        toast("Runtime-Schutz", notice, true);
}

std::string App::runtime_switch_state(const std::string &id) const
{
    if (!play::runtime_built(id))
        return {};
    const guard::State state = guard::load();
    const auto it = state.runtimes.find(id);
    if (it == state.runtimes.end())
        return {};
    if (it->second.auto_disabled)
        return "Automatisch aus";
    return it->second.user_enabled ? std::string() : "Ausgeschaltet";
}

void App::runtime_menu(const RuntimeInfo &info)
{
    std::vector<MenuItem> items;
    std::string text = std::string(info.engines) + "\n\nGrundlage: " + info.basis + "\n\nStand: " + info.detail;
    const std::string id = info.id;
    if (play::runtime_built(id))
    {
        const guard::State state = guard::load();
        const auto it = state.runtimes.find(id);
        const guard::RuntimeSwitch s = it == state.runtimes.end() ? guard::RuntimeSwitch{} : it->second;
        const bool on = s.user_enabled && !s.auto_disabled;
        text += "\n\nSchalter: " + std::string(on ? "an" : s.auto_disabled ? "automatisch aus – " + s.reason : "aus") +
                "\nFehlstarts in Folge: " + std::to_string(s.failed_starts) + " von " +
                std::to_string(guard::kDisableAfter) + " · unsauber beendet: " + std::to_string(s.unclean_total);
        items.push_back({on ? "Runtime ausschalten" : "Runtime einschalten", [this, id, on, name = std::string(info.name)] {
                             if (guard::set_runtime_enabled(id, !on))
                                 toast(on ? "Runtime ausgeschaltet" : "Runtime eingeschaltet",
                                       name + (on ? " – ihre Spiele starten nicht, bis du sie wieder einschaltest"
                                                  : " – Fehlstart-Zähler zurückgesetzt"));
                             else
                                 toast("Nicht gespeichert", guard::state_path() + " ist nicht beschreibbar", true);
                         }});
    }
    if (id == "linux") // --- PokeMMO (app_pokemmo.cpp)
        items.push_back({"PokeMMO einrichten", [this] { pokemmo_menu(); }});
    items.push_back({"Schließen", [] {}});
    open_menu(info.name, text, std::move(items));
}

void App::guard_diagnose(std::vector<std::string> &lines) const
{
    lines.push_back("# Runtime-Schalter und Absturzschutz");
    std::vector<std::pair<std::string, std::string>> ids;
    for (const RuntimeInfo &info : akeno_runtimes())
        if (play::runtime_built(info.id))
            ids.emplace_back(info.id, info.name);
    for (const std::string &line : guard::diagnose_lines(ids))
        lines.push_back(line);
    lines.push_back(std::string("Hauptmenü-Kachel nach jeder Installation: ") + (tiles::auto_tile() ? "an" : "aus"));
    if (const auto log = fs::read_file(fs::join(platform::data_dir(), "launch/unregister.log"), 8 * 1024))
        for (const std::string &line : split(*log, '\n'))
            if (!line.empty())
                lines.push_back("Hauptmenü entfernen · " + sanitize_text(line, 160));
    const net::ImageFetcher::Stats files = images_->files().stats();
    lines.push_back("Bild-Cache: " + std::to_string(files.files) + " Dateien, " + format_bytes(files.bytes) + " · " +
                    std::to_string(files.downloads) + " geladen, " + std::to_string(files.revalidated) +
                    " per ETag bestätigt, " + std::to_string(files.failures) + " Fehler (Grenze 256 MiB, LRU)");
}

void App::shortcut_icon(const GameProfile &profile, Pixels &icon)
{
    // The game's own store artwork: the library copy, a local file, the cache, or a fetch now.
    std::vector<std::string> files = {fs::join(library_dir(profile.id), "cover.png")};
    if (!profile.cover.empty() && profile.cover[0] == '/')
        files.push_back(profile.cover);
    else if (is_https_url(profile.cover))
    {
        std::string cached = images_->cached_file(profile.cover);
        if (cached.empty())
        {
            const net::ImageFile file = images_->files().fetch(profile.cover);
            if (file.ok())
                cached = file.path;
        }
        files.push_back(cached);
    }
    for (const std::string &file : files)
        if (!file.empty())
            if (const auto data = fs::read_file(file, 16 * 1024 * 1024); data && decode_image(*data, 1024, 1024, icon))
                return;
    if (is_https_url(profile.cover))
        images_->files().mark_undecodable(profile.cover, "kein lesbares Kachelbild");
    icon = Pixels();
}

void App::tiles_job_done(const Job &job)
{
    if (job.state != JobState::Done || job.kind != JobKind::Install || !job.component.empty())
        return;
    if (job.library)
    {
        std::vector<std::string> roots;
        for (const auto &root : roots_)
            roots.push_back(root.path);
        if (tiles::auto_tile() && tiles::tiles_for_game(roots, job.profile).empty())
            if (const auto profile = read_profile(job.profile))
                add_shortcut(*profile);
        return;
    }
    // A port finished installing: put the user's own dump where its import profile says.
    for (const recomp::Pending &pending : recomp::take_pending(job.title_id))
    {
        const int index = game_index_by_id(pending.game_id);
        std::string folder;
        for (const auto &root : roots_)
            if (fs::is_dir(fs::join(root.path, job.title_id)))
                folder = fs::join(root.path, job.title_id);
        if (index < 0 || folder.empty())
        {
            toast("Original nicht eingerichtet", job.title + ": Port oder Katalogeintrag nicht gefunden", true);
            continue;
        }
        const Game &port = games_[static_cast<std::size_t>(index)];
        int slot = -1;
        for (std::size_t s = 0; s < port.setup.size(); ++s)
            if (port.setup[s].key == pending.slot)
                slot = static_cast<int>(s);
        std::string destination, error;
        if (recomp::place_dump(port, slot, folder, pending.path, destination, error))
            toast("Original eingerichtet", port.title + ": " + destination);
        else
            toast("Original nicht eingerichtet", port.title + ": " + error, true);
    }
}

void App::dump_port_items(const LocalGame &game, std::string &text, std::vector<MenuItem> &items)
{
    const Detection &d = game.detection;
    const auto matches = recomp::find_ports(d, game.path, games_);
    for (std::size_t k = 0; k < matches.size() && k < 3; ++k)
    {
        const recomp::Match m = matches[k];
        const int index = static_cast<int>(m.game);
        const Game port = games_[m.game];
        const InstalledTitle *installed = installed_for(port);
        text += "\nPassender PS5-Port: " + port.title + " – " + m.reason +
                (port.needs.empty() ? "" : "\n  benötigt: " + port.needs);
        const bool copyable = m.slot >= 0 && (port.setup[static_cast<std::size_t>(m.slot)].kind == "file" ||
                                              port.setup[static_cast<std::size_t>(m.slot)].kind == "image");
        if (m.slot >= 0 && !copyable)
            text += "\n  Dieses Original muss für den Port entpackt werden (" +
                    port.setup[static_cast<std::size_t>(m.slot)].kind + "); das kann Akeno noch nicht.";
        if (copyable)
        {
            const Game::SetupSlot &slot = port.setup[static_cast<std::size_t>(m.slot)];
            const std::string path = game.path;
            if (installed)
            {
                const std::string folder = installed->folder;
                items.push_back({"Original in " + port.title + " einrichten", [this, port, m, folder, path] {
                                     std::string destination, error;
                                     if (recomp::place_dump(port, m.slot, folder, path, destination, error))
                                         toast("Original eingerichtet", destination);
                                     else
                                         toast("Nicht eingerichtet", error, true);
                                 }});
            }
            else
                items.push_back({port.title + " installieren und Original einrichten",
                                 [this, port, slot, path] {
                                     recomp::add_pending({port.title_id, port.id, slot.key, path});
                                     install(port);
                                 }});
            if (!slot.made.empty())
                text += "\n  Der erste Start des Ports macht daraus " + slot.made + ".";
        }
        items.push_back({(installed ? "Port öffnen: " : "Port ansehen: ") + port.title,
                         [this, index] { open_detail(index); }});
    }
    if (matches.empty())
        text += "\nKein passender Port im Katalog. " + d.advice;
    else if (matches.front().slot < 0)
        text += "\nDer Port liest dein Original selbst ein; wohin es gehört, steht in seiner Beschreibung.";
}

} // namespace akeno::ui
