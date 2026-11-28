// Akeno Gaming Hub - library menus for RPG Maker games (integrated EasyRPG runtime):
// whether the game needs the RTP and where it goes, and the game's saves.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/app.hpp"

#include "play/rpgmaker.hpp"

namespace akeno::ui
{

namespace
{

const char *rtp_label(rpgmaker::Rtp state)
{
    switch (state)
    {
    case rpgmaker::Rtp::NotNeeded: return "RTP: nicht nötig";
    case rpgmaker::Rtp::Installed: return "RTP: gefunden";
    case rpgmaker::Rtp::Missing: return "RTP fehlt – so geht's";
    case rpgmaker::Rtp::Unknown: break;
    }
    return "RTP: prüfen";
}

} // namespace

void App::easyrpg_menu_items(const GameProfile &profile, std::vector<MenuItem> &items)
{
    if (profile.runtime != "easyrpg")
        return;
    const GameProfile copy = profile;
    const rpgmaker::RtpStatus rtp = rpgmaker::rtp_status(profile);
    items.push_back({rtp_label(rtp.state), [this, copy] { rtp_menu(copy); }});
    const std::size_t saves = rpgmaker::list_saves(profile.saves).size();
    items.push_back({"Spielstände (" + std::to_string(saves) + ")", [this, copy] { saves_menu(copy); }});
}

void App::rtp_menu(const GameProfile &profile)
{
    const rpgmaker::RtpStatus rtp = rpgmaker::rtp_status(profile);
    const GameProfile copy = profile;
    std::string text = rtp.summary + "\n";
    if (rtp.state == rpgmaker::Rtp::Missing || (rtp.state == rpgmaker::Rtp::Unknown && rtp.root.empty()))
        text += rpgmaker::rtp_advice(rtp);
    else if (!rtp.root.empty())
        text += "Akeno gibt " + rtp.root + " an den Player weiter.";
    else
        text += "Das Spiel bringt seine Grafiken und Klänge selbst mit.";
    std::vector<MenuItem> items;
    items.push_back({"Erneut prüfen", [this, copy] { rtp_menu(copy); }});
    items.push_back({"Zurück", [this, copy] { profile_menu(copy); }});
    open_menu("RTP – " + profile.title, text, std::move(items));
}

void App::saves_menu(const GameProfile &profile)
{
    const GameProfile copy = profile;
    const auto saves = rpgmaker::list_saves(profile.saves);
    std::vector<MenuItem> items;
    if (!saves.empty())
        items.push_back({"Alle sichern", [this, copy] {
                             std::string error;
                             const std::string target = rpgmaker::backup_saves(copy, error);
                             if (target.empty())
                                 toast("Sicherung fehlgeschlagen", error, true);
                             else
                                 toast("Spielstände gesichert", target);
                             saves_menu(copy);
                         }});
    // The menu does not scroll: at most eight slots (RPG Maker games have fifteen).
    for (std::size_t i = 0; i < saves.size() && i < 8; ++i)
    {
        const rpgmaker::SaveSlot save = saves[i];
        items.push_back({rpgmaker::format_save(save), [this, copy, save] {
                             std::vector<MenuItem> confirm;
                             confirm.push_back({"Abbrechen", [this, copy] { saves_menu(copy); }});
                             confirm.push_back({"Endgültig löschen", [this, copy, save] {
                                                    std::string error;
                                                    if (rpgmaker::delete_save(copy, save.slot, error))
                                                        toast("Spielstand gelöscht",
                                                              "Slot " + std::to_string(save.slot) + " – " + copy.title);
                                                    else
                                                        toast("Nicht gelöscht", error, true);
                                                    saves_menu(copy);
                                                }});
                             open_menu("Slot " + std::to_string(save.slot) + " löschen?",
                                       rpgmaker::format_save(save) + "\n" + save.path +
                                           "\nDas lässt sich nicht rückgängig machen. Vorher sichern?",
                                       std::move(confirm));
                         }});
    }
    items.push_back({"Zurück", [this, copy] { profile_menu(copy); }});
    std::string text = saves.empty()        ? "Noch keine Spielstände."
                       : saves.size() == 1 ? "1 Spielstand"
                                           : std::to_string(saves.size()) + " Spielstände";
    if (saves.size() > 8)
        text += " (die ersten acht stehen hier; gesichert werden alle)";
    text += "\nOrdner: " + profile.saves + "\nSicherungen: " + rpgmaker::backup_root(profile.id) +
            "\nLöschen fragt nach; Deinstallieren lässt Spielstände immer stehen.";
    open_menu("Spielstände – " + profile.title, text, std::move(items));
}

} // namespace akeno::ui
