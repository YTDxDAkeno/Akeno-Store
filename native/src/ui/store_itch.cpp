// Akeno Gaming Hub - the itch.io store screen: sections, filters, a paged grid, detail pages.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A mode of the Store tab. Everything shown comes from stores/itch_store (feeds, data.json,
// the official API); this file only draws snapshots and turns buttons into requests. No
// network work happens on the render thread.
#include "core/fs.hpp"
#include "core/util.hpp"
#include "platform/platform.hpp"
#include "stores/itch_login.hpp"
#include "ui/app.hpp"

#include "qrcodegen.h"

#include <algorithm>
#include <cmath>

namespace akeno::ui
{
namespace
{

namespace ink
{
const Color panel{17, 21, 52, 255};
const Color panel_hi{30, 36, 84, 255};
const Color accent{139, 92, 246};
const Color accent2{88, 120, 255};
const Color glow{160, 110, 255};
const Color text{242, 244, 255};
const Color dim{172, 178, 222};
const Color muted{112, 120, 176};
const Color ok{52, 211, 153};
const Color warn{251, 191, 36};
const Color bad{248, 113, 113};
const Color itch{250, 92, 92};
} // namespace ink

constexpr float kMargin = 72;
constexpr float kTop = 132;
constexpr int kColumns = 5;
constexpr float kTileW = 250, kTileH = 198; // itch.io covers are 315 x 250
constexpr float kGapX = 47;
constexpr float kRowH = 292;
constexpr float kGridX = 410;
constexpr float kGridY = kTop + 150;
constexpr std::size_t kAhead = 10; // start the next page two rows before the end

enum ItchAction
{
    kItchInstall = 1,
    kItchPlay,
    kItchConnect,
    kItchBuy,
    kItchPage,
};

float approach(float current, float target, float dt, float speed = 12)
{
    return current + (target - current) * (1 - std::exp(-speed * dt));
}

struct Section
{
    std::string label;
    itch::ListSpec spec;
};

itch::ListSpec feed(const char *sort, const char *platform, const char *genre, const char *engine, const char *tag,
                    const char *price)
{
    itch::ListSpec spec;
    spec.query.sort = sort;
    spec.query.platform = platform;
    spec.query.genre = genre;
    spec.query.engine = engine;
    spec.query.tag = tag;
    spec.query.price = price;
    return spec;
}

std::vector<Section> make_sections(bool adult)
{
    std::vector<Section> s = {
        {"Beliebt", feed("", "", "", "", "", "")},
        {"Neu & beliebt", feed("new-and-popular", "", "", "", "", "")},
        {"Neuerscheinungen", feed("newest", "", "", "", "", "")},
        {"Top bewertet", feed("top-rated", "", "", "", "", "")},
        {"Bestseller", feed("top-sellers", "", "", "", "", "")},
        {"Kostenlos", feed("", "", "", "", "", "free")},
        {"Kostenpflichtig", feed("", "", "", "", "", "paid")},
        {"Im Angebot", feed("", "", "", "", "", "on-sale")},
        {"RPG Maker 2000/2003", feed("", "", "", "rpgmaker2k", "", "")},
        {"Browser (HTML5)", feed("", "web", "", "", "", "")},
        {"Multiplayer", feed("", "", "", "", "multiplayer", "")},
        {"Singleplayer", feed("", "", "", "", "singleplayer", "")},
        {"Horror", feed("", "", "", "", "horror", "")},
        {"Abenteuer", feed("", "", "adventure", "", "", "")},
        {"Rollenspiele", feed("", "", "rpg", "", "", "")},
        {"Simulation", feed("", "", "simulation", "", "", "")},
        {"Dating-Sims", feed("", "", "", "", "dating-sim", "")},
        {"Visual Novels", feed("", "", "visual-novel", "", "", "")},
        {"Fanprojekte", feed("", "", "", "", "fangame", "")},
    };
    itch::ListSpec catalog;
    catalog.kind = itch::ListSpec::Kind::Catalog;
    s.insert(s.begin() + 3, Section{"Gesamtkatalog (alle Feeds)", catalog});
    itch::ListSpec owned;
    owned.kind = itch::ListSpec::Kind::Owned;
    s.push_back({"Meine Spiele (Konto)", owned});
    if (adult)
        s.push_back({"Ab 18 (NSFW)", feed("", "", "", "", "nsfw", "")});
    return s;
}

struct Choice
{
    std::string label, value;
};

std::vector<Choice> chip_choices(int chip)
{
    switch (chip)
    {
    case 0:
        return {{"Rubrik", ""},         {"Beliebt", "popular"},      {"Neu & beliebt", "new-and-popular"},
                {"Neu", "newest"},      {"Top bewertet", "top-rated"}, {"Bestseller", "top-sellers"}};
    case 1:
        return {{"Alle", ""},       {"Windows", "windows"}, {"Linux", "linux"},
                {"macOS", "osx"},   {"Android", "android"}, {"Browser", "web"}};
    case 2:
    {
        std::vector<Choice> engines = {{"Alle", ""}};
        for (const itch::Engine &engine : itch::engines())
            engines.push_back({engine.name, engine.id});
        return engines;
    }
    case 3:
        return {{"Alle", ""}, {"Kostenlos", "free"}, {"Kostenpflichtig", "paid"}, {"Im Angebot", "on-sale"}};
    default:
        return {{"Alle", ""},
                {"Direkt installierbar", "direct"},
                {"Runtime erforderlich", "runtime"},
                {"Experimentell", "experimental"},
                {"Noch nicht getestet", "untested"},
                {"Nicht kompatibel", "incompatible"}};
    }
}

const char *chip_title(int chip)
{
    static const char *titles[] = {"Sortierung", "Plattform", "Engine", "Preis", "Akeno"};
    return titles[std::clamp(chip, 0, 4)];
}
constexpr int kChips = 5;

Color fit_color(itch::Fit fit)
{
    switch (fit)
    {
    case itch::Fit::Direct:
        return ink::ok;
    case itch::Fit::Experimental:
        return ink::warn;
    case itch::Fit::NeedsRuntime:
        return ink::accent2;
    case itch::Fit::Untested:
        return {150, 160, 200};
    case itch::Fit::Incompatible:
        return ink::bad;
    }
    return ink::muted;
}

const char *fit_short(itch::Fit fit)
{
    switch (fit)
    {
    case itch::Fit::Direct:
        return "Direkt installierbar";
    case itch::Fit::NeedsRuntime:
        return "Runtime erforderlich";
    case itch::Fit::Experimental:
        return "Experimentell";
    case itch::Fit::Untested:
        return "Ungetestet";
    case itch::Fit::Incompatible:
        return "Nicht kompatibel";
    }
    return "";
}

std::string platforms_text(const itch::Platforms &p)
{
    std::string out;
    const auto add = [&](bool on, const char *name) {
        if (on)
            out += (out.empty() ? "" : ", ") + std::string(name);
    };
    add(p.windows, "Windows");
    add(p.linux, "Linux");
    add(p.osx, "macOS");
    add(p.android, "Android");
    add(p.html, "Browser");
    return out.empty() ? "keine Angabe" : out;
}

// RFC 822 feed dates ("Thu, 29 Sep 2016 12:40:25 GMT") and ISO dates, shortened for display.
std::string short_date(const std::string &date)
{
    static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (date.size() >= 16 && date[3] == ',')
    {
        const std::string month = date.substr(8, 3);
        for (int m = 0; m < 12; ++m)
            if (month == months[m])
            {
                char text[16];
                std::snprintf(text, sizeof text, "%s.%02d.%s", date.substr(5, 2).c_str(), m + 1,
                              date.substr(12, 4).c_str());
                return text;
            }
        return date.substr(5, 11);
    }
    if (date.size() >= 10 && date[4] == '-')
        return date.substr(8, 2) + "." + date.substr(5, 2) + "." + date.substr(0, 4);
    return date;
}

} // namespace

struct App::ItchUi
{
    bool active = false;
    enum class Focus
    {
        Sections,
        Filters,
        Grid
    } focus = Focus::Sections;
    std::vector<Section> sections;
    int section = 0;
    float section_delay = -1; // opens the focused section shortly after the last move
    std::string search;
    std::string values[kChips];
    int chip = 0;
    std::string list;
    int index = 0;
    float scroll = 0, sections_scroll = 0;
    itch::ListView view;
    std::uint64_t view_generation = ~0ull;
    std::size_t view_first = ~std::size_t(0);
    // keyboard
    bool typing = false;
    std::string saved_query;
    // detail page
    bool detail = false;
    itch::Entry entry;
    std::optional<itch::Details> details;
    std::uint64_t details_generation = ~0ull;
    int button = 0;
    float detail_scroll = 0, detail_target = 0, anim = 0;
    // connect screen
    bool connect = false;
    bool device = false;
    std::unique_ptr<itch::Connect> login;
    itch::Connect::State login_state;
    Texture qr;
    std::string qr_for;
};

namespace
{
// A QR code texture (white quiet zone), as App::open_qr draws it.
Texture qr_texture(Gfx &gfx, const std::string &text)
{
    std::vector<std::uint8_t> qr(qrcodegen_BUFFER_LEN_MAX), temp(qrcodegen_BUFFER_LEN_MAX);
    if (text.empty() || !qrcodegen_encodeText(text.c_str(), temp.data(), qr.data(), qrcodegen_Ecc_MEDIUM,
                                              qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true))
        return Texture();
    const int size = qrcodegen_getSize(qr.data());
    const int scale = std::max(1, 420 / (size + 8));
    Pixels pixels;
    pixels.width = pixels.height = (size + 8) * scale;
    pixels.rgba.assign(static_cast<std::size_t>(pixels.width) * pixels.height, 0xFFFFFFFFu);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (qrcodegen_getModule(qr.data(), x, y))
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx)
                        pixels.rgba[static_cast<std::size_t>((y + 4) * scale + dy) * pixels.width + (x + 4) * scale + dx] =
                            0xFF1A0E0Bu;
    return gfx.upload(pixels);
}
} // namespace

void App::ItchUiDelete::operator()(ItchUi *ui) const { delete ui; }

void App::itch_init()
{
    itch_store_ = std::make_unique<itch::Store>(*http_, platform::cache_dir());
    itch_store_->set_allow_adult(settings_.adult);
    itch_store_->set_key(itch_key_);
    itch_.reset(new ItchUi());
    itch_->sections = make_sections(settings_.adult);
}

bool App::itch_active() const { return itch_ && itch_->active && tab_ == Tab::Store; }

void App::itch_enter()
{
    tab_ = Tab::Store;
    fade_ = 0;
    itch_->active = true;
    itch_->focus = ItchUi::Focus::Grid;
    in_tabs_ = false;
    if (itch_->list.empty())
        itch_open_list();
}

void App::itch_key_changed()
{
    if (!itch_store_)
        return;
    itch_store_->set_key(itch_key_);
    if (itch_->active)
        itch_open_list();
}

void App::itch_open_list()
{
    ItchUi &ui = *itch_;
    ui.section = std::clamp(ui.section, 0, static_cast<int>(ui.sections.size()) - 1);
    itch::ListSpec spec = ui.sections[static_cast<std::size_t>(ui.section)].spec;
    if (spec.kind == itch::ListSpec::Kind::Feed)
    {
        // The filter bar narrows the section; an empty value keeps the section's own choice.
        if (!ui.values[0].empty())
            spec.query.sort = ui.values[0] == "popular" ? "" : ui.values[0];
        if (!ui.values[1].empty())
            spec.query.platform = ui.values[1];
        if (!ui.values[2].empty())
            spec.query.engine = ui.values[2];
        if (!ui.values[3].empty())
            spec.query.price = ui.values[3];
    }
    spec.fit = ui.values[4];
    ui.list = itch_store_->open(spec);
    ui.index = 0;
    ui.scroll = 0;
    ui.section_delay = -1;
    itch_store_->focus(ui.list, 0, kAhead);
    itch_refresh_view(true);
}

void App::itch_refresh_view(bool force)
{
    ItchUi &ui = *itch_;
    const std::size_t first = static_cast<std::size_t>(std::max(0.0f, std::floor(ui.scroll / kRowH))) * kColumns;
    if (!force && ui.view_generation == itch_store_->generation() && ui.view_first == first)
        return;
    ui.view_generation = itch_store_->generation();
    ui.view_first = first;
    ui.view = itch_store_->view(ui.list, first, kColumns * 4);
}

void App::itch_open_detail(const itch::Entry &entry)
{
    ItchUi &ui = *itch_;
    ui.detail = true;
    ui.entry = entry;
    ui.details.reset();
    ui.details_generation = ~0ull;
    ui.button = 0;
    ui.detail_scroll = ui.detail_target = 0;
    ui.anim = 0;
    itch_store_->want_details(entry);
}

void App::itch_update(float dt)
{
    if (!itch_)
        return;
    ItchUi &ui = *itch_;
    if (ui.section_delay >= 0 && (ui.section_delay -= dt) < 0)
        itch_open_list();
    if (ui.connect && ui.login)
    {
        ui.login_state = ui.login->state();
        if (ui.login_state.qr != ui.qr_for)
        {
            ui.qr_for = ui.login_state.qr;
            ui.qr = qr_texture(gfx_, ui.qr_for);
        }
        if (const auto key = ui.login->take_key())
        {
            std::string error;
            if (set_itch_key(*key, error))
                toast("itch.io verbunden", "Als " + ui.login_state.user + " – Käufe, Suche und Dateien sind jetzt da");
            else
                toast("Schlüssel nicht gespeichert", error, true);
        }
    }
    if (!ui.active && !ui.detail)
        return;
    const float target = std::max(0.0f, (ui.index / kColumns - 1) * kRowH);
    ui.scroll = approach(ui.scroll, target, dt, 12);
    ui.sections_scroll = approach(ui.sections_scroll, std::max(0.0f, ui.section * 50.0f - 560.0f), dt, 12);
    if (ui.active)
        itch_refresh_view(false);
    if (ui.detail)
    {
        ui.anim = std::min(1.0f, ui.anim + dt * 4.5f);
        ui.detail_scroll = approach(ui.detail_scroll, ui.detail_target, dt, 12);
        if (ui.details_generation != itch_store_->generation())
        {
            ui.details_generation = itch_store_->generation();
            ui.details = itch_store_->details(ui.entry.game.id);
        }
    }
}

bool App::itch_keyboard()
{
    if (!itch_)
        return false;
    ItchUi &ui = *itch_;
    if (!ui.typing)
    {
        ui.active = false; // the regular store search (e.g. from Entdecken) shows the regular store
        return false;
    }
    if (query_.size() > 60)
        query_.resize(60);
    if (keyboard_)
        return true; // still typing; the regular store is left alone
    const std::string text = trim(query_);
    query_ = ui.saved_query;
    ui.typing = false;
    if (text.empty())
        return true;
    ui.search = text;
    itch::ListSpec spec;
    spec.kind = itch::ListSpec::Kind::Search;
    spec.text = text;
    if (!ui.sections.empty() && ui.sections.front().spec.kind == itch::ListSpec::Kind::Search)
        ui.sections.front() = {"Suche: " + text, spec};
    else
        ui.sections.insert(ui.sections.begin(), {"Suche: " + text, spec});
    ui.section = 0;
    ui.focus = ItchUi::Focus::Grid;
    itch_open_list();
    return true;
}

// ---------------------------------------------------------------------------------------
// Input

bool App::itch_press(Button button)
{
    if (!itch_)
        return false;
    ItchUi &ui = *itch_;
    if (ui.connect)
    {
        const itch::Connect::Phase phase = ui.login_state.phase;
        if (button == Button::Circle)
        {
            ui.login.reset(); // closes the pairing page with the screen
            ui.connect = false;
            ui.qr = Texture();
            ui.qr_for.clear();
        }
        else if (button == Button::Cross && (phase == itch::Connect::Phase::Failed || phase == itch::Connect::Phase::Done))
        {
            if (phase == itch::Connect::Phase::Done)
            {
                ui.login.reset();
                ui.connect = false;
            }
            else
                itch_connect(ui.device);
        }
        else if (button == Button::Square)
            itch_connect(!ui.device);
        return true;
    }
    if (ui.detail)
    {
        std::vector<int> actions;
        const itch::Entry &e = ui.details ? ui.details->entry : ui.entry;
        // Same order as draw_itch_detail.
        const GameProfile *profile = profile_for(e.game);
        const bool paid = ui.details ? ui.details->paid : !e.game.free;
        if (profile)
            actions.push_back(kItchPlay);
        if (itch::fit_installable(e.verdict.fit))
            actions.push_back(itch_key_.empty() ? kItchConnect : paid ? kItchBuy : kItchInstall);
        else if (paid)
            actions.push_back(kItchBuy);
        actions.push_back(kItchPage);
        switch (button)
        {
        case Button::Left:
            ui.button = std::max(0, ui.button - 1);
            break;
        case Button::Right:
            ui.button = std::min(static_cast<int>(actions.size()) - 1, ui.button + 1);
            break;
        case Button::Down:
            ui.detail_target = std::min(ui.detail_target + 180, 1800.0f);
            break;
        case Button::Up:
            ui.detail_target = std::max(0.0f, ui.detail_target - 180);
            break;
        case Button::Cross:
            if (ui.button < static_cast<int>(actions.size()))
                itch_run_action(actions[static_cast<std::size_t>(ui.button)]);
            break;
        case Button::Circle:
            ui.detail = false;
            break;
        default:
            break;
        }
        return true;
    }
    if (!itch_active() || in_tabs_)
        return false;
    if (button == Button::L1 || button == Button::R1 || button == Button::Options)
        return false; // tabs and settings stay reachable
    if (button == Button::L2 || button == Button::R2)
    {
        const int count = static_cast<int>(ui.sections.size());
        ui.section = (ui.section + (button == Button::R2 ? 1 : count - 1)) % count;
        ui.section_delay = 0.35f;
        return true;
    }
    if (button == Button::Triangle)
    {
        ui.typing = true;
        ui.saved_query = query_;
        query_ = ui.search;
        keyboard_ = true;
        return true;
    }
    const int count = static_cast<int>(ui.view.count);
    switch (ui.focus)
    {
    case ItchUi::Focus::Sections:
        if (button == Button::Up)
        {
            if (ui.section == 0)
                in_tabs_ = true;
            else
            {
                --ui.section;
                ui.section_delay = 0.35f;
            }
        }
        else if (button == Button::Down && ui.section + 1 < static_cast<int>(ui.sections.size()))
        {
            ++ui.section;
            ui.section_delay = 0.35f;
        }
        else if (button == Button::Right || button == Button::Cross)
        {
            if (ui.section_delay >= 0)
                itch_open_list();
            ui.focus = ItchUi::Focus::Grid;
        }
        else if (button == Button::Circle)
        {
            ui.active = false; // back to the regular store list
            filter_focus_ = true;
        }
        return true;
    case ItchUi::Focus::Filters:
        if (button == Button::Left)
        {
            if (ui.chip == 0)
                ui.focus = ItchUi::Focus::Sections;
            else
                --ui.chip;
        }
        else if (button == Button::Right)
            ui.chip = std::min(kChips - 1, ui.chip + 1);
        else if (button == Button::Down || button == Button::Circle)
            ui.focus = ItchUi::Focus::Grid;
        else if (button == Button::Up)
            in_tabs_ = true;
        else if (button == Button::Cross || button == Button::Square)
        {
            // Cross: next value, Square: previous value.
            const auto choices = chip_choices(ui.chip);
            int at = 0;
            for (std::size_t i = 0; i < choices.size(); ++i)
                if (choices[i].value == ui.values[ui.chip])
                    at = static_cast<int>(i);
            const int n = static_cast<int>(choices.size());
            at = (at + (button == Button::Cross ? 1 : n - 1)) % n;
            ui.values[ui.chip] = choices[static_cast<std::size_t>(at)].value;
            ui.section_delay = 0.45f;
        }
        return true;
    case ItchUi::Focus::Grid:
        break;
    }
    const int before = ui.index;
    switch (button)
    {
    case Button::Left:
        if (ui.index % kColumns == 0)
            ui.focus = ItchUi::Focus::Sections;
        else
            --ui.index;
        break;
    case Button::Right:
        if (ui.index + 1 < count && (ui.index + 1) % kColumns != 0)
            ++ui.index;
        break;
    case Button::Up:
        if (ui.index >= kColumns)
            ui.index -= kColumns;
        else
            ui.focus = ItchUi::Focus::Filters;
        break;
    case Button::Down:
        if (ui.index + kColumns < count)
            ui.index += kColumns;
        else if (ui.index / kColumns < (count - 1) / kColumns)
            ui.index = count - 1;
        break;
    case Button::Cross:
    {
        const std::size_t at = static_cast<std::size_t>(ui.index);
        if (at >= ui.view.first && at - ui.view.first < ui.view.entries.size() && ui.view.entries[at - ui.view.first])
            itch_open_detail(*ui.view.entries[at - ui.view.first]);
        break;
    }
    case Button::Square:
        if (ui.view.stalled)
            itch_store_->more(ui.list);
        else
        {
            itch_store_->refresh(ui.list);
            toast("itch.io", "Die Rubrik wird neu geladen");
        }
        break;
    case Button::Circle:
        ui.focus = ItchUi::Focus::Sections;
        break;
    default:
        break;
    }
    if (ui.index != before)
        itch_store_->focus(ui.list, static_cast<std::size_t>(ui.index), kAhead);
    return true;
}

void App::itch_run_action(int kind)
{
    ItchUi &ui = *itch_;
    const itch::Entry e = ui.details ? ui.details->entry : ui.entry;
    switch (kind)
    {
    case kItchPlay:
        if (const GameProfile *profile = profile_for(e.game))
            play(*profile);
        break;
    case kItchConnect:
        itch_menu();
        break;
    case kItchBuy:
        open_qr("Auf itch.io kaufen", e.game.page_url);
        toast("Kauf auf itch.io", "Nach dem Kauf erscheint das Spiel unter „Meine Spiele“ und lässt sich installieren");
        break;
    case kItchInstall:
        if (e.verdict.fit == itch::Fit::Untested)
            toast("Wird analysiert", "Akeno lädt die Dateien, erkennt die Engine und installiert nur Spielbares");
        install(e.game);
        break;
    case kItchPage:
        open_qr(e.game.title, e.game.page_url);
        break;
    }
}

void App::itch_connect(bool device)
{
    ItchUi &ui = *itch_;
    ui.connect = true;
    ui.device = device;
    ui.qr = Texture();
    ui.qr_for.clear();
    ui.login.reset();
    ui.login = std::make_unique<itch::Connect>(*http_, itch::load_oauth_config(fs::join(platform::data_dir(), "itch-oauth.json")));
    ui.login->start(device ? itch::Connect::Mode::Device : itch::Connect::Mode::Pairing);
    ui.login_state = ui.login->state();
}

bool App::itch_hints(std::vector<std::pair<Button, std::string>> &hints) const
{
    if (!itch_)
        return false;
    if (itch_->connect)
    {
        const itch::Connect::Phase phase = itch_->login_state.phase;
        hints.clear();
        if (phase == itch::Connect::Phase::Failed)
            hints.push_back({Button::Cross, "Neu starten"});
        else if (phase == itch::Connect::Phase::Done)
            hints.push_back({Button::Cross, "Fertig"});
        hints.push_back({Button::Square, itch_->device ? "Per Handy (WLAN)" : "Per itch.io-QR-Login"});
        hints.push_back({Button::Circle, "Schließen"});
        return true;
    }
    if (itch_->detail)
    {
        hints = {{Button::Cross, "Ausführen"}, {Button::Up, "Blättern"}, {Button::Circle, "Zurück"}};
        return true;
    }
    if (!itch_active() || in_tabs_)
        return false;
    if (itch_->focus == ItchUi::Focus::Filters)
        hints = {{Button::Cross, "Nächster Wert"}, {Button::Square, "Voriger Wert"}, {Button::Circle, "Zurück"}};
    else
        hints = {{Button::Cross, "Öffnen"},
                 {Button::Square, itch_->view.stalled ? "Weitersuchen" : "Neu laden"},
                 {Button::Triangle, "Suchen"},
                 {Button::L2, "Rubrik"},
                 {Button::Circle, "Zurück"}};
    return true;
}

// ---------------------------------------------------------------------------------------
// Drawing

void App::draw_itch_tile(const itch::Entry *entry, float x, float y, bool focused)
{
    const float pop = focused ? 1 + 0.06f * std::min(1.0f, focus_pop_ * 2) : 1;
    const float w = kTileW * pop, h = kTileH * pop;
    const Rect r{x + (kTileW - w) / 2, y + (kTileH - h) / 2, w, h};
    if (focused)
        gfx_.glow(r, 22, ink::glow.with_alpha(0.45f), 20);
    if (!entry)
    {
        // Not loaded yet (or given back to save memory): a neutral tile, no invented art.
        const float pulse = 0.5f + 0.5f * std::sin(time_ * 3 + x * 0.01f);
        gfx_.rounded(r, 22, {30, 36, 84, static_cast<std::uint8_t>(150 + 60 * pulse)});
        return;
    }
    const Game &g = entry->game;
    const std::string &art = g.cover_url;
    if (const Texture *t = images_->get(art, static_cast<int>(kTileW), static_cast<int>(kTileH), 22))
        gfx_.image(*t, r);
    else
        draw_missing_cover(g.title, r, 22, !art.empty() && !images_->failed(art));
    const bool installed = profile_for(g) != nullptr;
    const std::string badge = installed ? "Installiert" : fit_short(entry->verdict.fit);
    const Color fill = installed ? ink::ok : fit_color(entry->verdict.fit);
    draw_badge(badge, r.x + 10, r.y + 10, fill.with_alpha(0.92f), {10, 12, 24});
    if (focused)
        gfx_.rounded_outline(r, 22, 3, {255, 255, 255, 210});
    gfx_.text(g.title, x + 2, y + kTileH + 14, 21, focused ? ink::text : ink::dim, Weight::Bold, Align::Left, kTileW - 4);
    gfx_.text(g.price + " · " + g.developer, x + 2, y + kTileH + 42, 17, ink::muted, Weight::Regular, Align::Left,
              kTileW - 4);
}

void App::draw_itch_teaser(const Rect &area)
{
    gfx_.rounded(area, 26, ink::panel);
    gfx_.rounded({area.x, area.y, 10, area.h}, 5, ink::itch);
    gfx_.text("itch.io – der ganze Store", area.x + 44, area.y + 36, 34, ink::text, Weight::Bold);
    gfx_.paragraph("Alle Rubriken von itch.io mit Seiten zum Weiterblättern: Neuerscheinungen, Bestseller, Top "
                   "bewertet, kostenlos und kostenpflichtig, Genres, Tags, Plattformen und Engines. Jedes Spiel zeigt "
                   "ehrlich, ob Akeno es heute spielen kann, welche Runtime fehlt oder ob die Engine erst beim "
                   "Download geprüft wird. Mit deinem itch.io-Konto: Suche, Dateien, Größen und deine Käufe.",
                   {area.x + 44, area.y + 96, area.w - 88, 200}, 23, ink::dim, 6);
    draw_button("itch.io-Store öffnen", {area.x + 44, area.y + area.h - 104, 380, 64}, true, true);
    draw_glyph(Button::Cross, area.x + 450, area.y + area.h - 90, 34);
    gfx_.text("oder Rechts öffnet den Store", area.x + 494, area.y + area.h - 86, 20, ink::muted);
}

void App::draw_itch_store()
{
    ItchUi &ui = *itch_;
    const bool live = !in_tabs_;
    // Sections.
    const Rect clip{0, kTop, 400, kHeight - kTop - 96};
    gfx_.set_clip(&clip);
    float y = kTop + 8 - ui.sections_scroll;
    gfx_.text("itch.io", kMargin + 4, y, 26, ink::itch, Weight::Bold);
    y += 46;
    for (std::size_t i = 0; i < ui.sections.size(); ++i, y += 50)
    {
        if (y + 46 < kTop || y > kHeight - 96)
            continue;
        const bool selected = static_cast<int>(i) == ui.section;
        const bool focused = selected && live && ui.focus == ItchUi::Focus::Sections;
        const Rect r{kMargin, y, 300, 46};
        if (focused)
        {
            gfx_.glow(r, 23, ink::glow.with_alpha(0.3f), 10);
            gfx_.rounded(r, 23, ink::accent);
        }
        else if (selected)
            gfx_.rounded(r, 23, {255, 255, 255, 26});
        gfx_.text(ui.sections[i].label, r.x + 22, r.y + 10, 20, selected ? ink::text : ink::dim,
                  selected ? Weight::Bold : Weight::Regular, Align::Left, 266);
    }
    gfx_.set_clip(nullptr);

    // Filter bar.
    float cx = kGridX;
    for (int c = 0; c < kChips; ++c)
    {
        std::string value;
        for (const Choice &choice : chip_choices(c))
            if (choice.value == ui.values[c])
                value = choice.label;
        const std::string label = std::string(chip_title(c)) + ": " + value;
        const float w = gfx_.measure(label, 19, Weight::Bold) + 44;
        const bool focused = live && ui.focus == ItchUi::Focus::Filters && ui.chip == c;
        const Rect r{cx, kTop + 6, w, 50};
        if (focused)
            gfx_.glow(r, 25, ink::glow.with_alpha(0.35f), 10);
        gfx_.rounded(r, 25, focused ? ink::accent : !ui.values[c].empty() ? ink::panel_hi : ink::panel);
        gfx_.text(label, r.x + 22, r.y + 13, 19, !ui.values[c].empty() || focused ? ink::text : ink::dim, Weight::Bold);
        cx += w + 14;
    }
    // Search field.
    const Rect search{cx, kTop + 6, kWidth - kMargin - cx, 50};
    if (search.w > 160)
    {
        gfx_.rounded(search, 25, ink::panel);
        draw_glyph(Button::Triangle, search.x + 12, search.y + 9, 32);
        gfx_.text(ui.search.empty() ? "Suchen" : ui.search, search.x + 54, search.y + 13, 19,
                  ui.search.empty() ? ink::muted : ink::text, Weight::Bold, Align::Left, search.w - 70);
    }

    // Status line: what is loaded, and what the interfaces cannot say.
    const itch::ListView &v = ui.view;
    const Section &section = ui.sections[static_cast<std::size_t>(std::clamp(ui.section, 0, static_cast<int>(ui.sections.size()) - 1))];
    std::string status = section.label + " · ";
    if (v.count == 0 && (v.loading || ui.section_delay >= 0))
        status += "wird geladen …";
    else if (v.end)
        status += std::to_string(v.count) + " Spiele";
    else
        status += std::to_string(v.count > 36 ? v.count - 36 : v.count) + " geladen, weitere Seiten beim Blättern";
    if (v.offline)
        status += " · offline (aus dem Cache)";
    if (!itch_store_->has_key())
        status += " · ohne Konto: keine Suche, keine Dateigrößen";
    gfx_.text(status, kGridX, kTop + 74, 19, ink::dim, Weight::Regular, Align::Left, kWidth - kGridX - kMargin);
    const std::string note = !v.error.empty() ? v.error : v.note;
    if (!note.empty())
        gfx_.text(note, kGridX, kTop + 104, 18, !v.error.empty() ? ink::warn : ink::muted, Weight::Regular, Align::Left,
                  kWidth - kGridX - kMargin);

    // Grid.
    const Rect grid_clip{kGridX - 20, kGridY - 16, kWidth - kGridX + 20, kHeight - kGridY - 80};
    gfx_.set_clip(&grid_clip);
    const float top = kGridY - ui.scroll;
    for (std::size_t k = 0; k < v.entries.size(); ++k)
    {
        const std::size_t i = v.first + k;
        const int column = static_cast<int>(i) % kColumns, row = static_cast<int>(i) / kColumns;
        const float x = kGridX + column * (kTileW + kGapX), yy = top + row * kRowH;
        if (yy > kHeight || yy + kRowH < kGridY - 40)
            continue;
        const bool focused = live && ui.focus == ItchUi::Focus::Grid && static_cast<int>(i) == ui.index;
        draw_itch_tile(v.entries[k] ? &*v.entries[k] : nullptr, x, yy, focused);
    }
    if (v.count == 0)
    {
        const std::string empty = v.loading || ui.section_delay >= 0 ? "itch.io wird gefragt …"
                                  : !v.error.empty()                ? "Diese Rubrik ist gerade nicht erreichbar"
                                                                    : "Keine Spiele in dieser Auswahl";
        gfx_.text(empty, kGridX, kGridY + 30, 28, ink::dim, Weight::Bold);
    }
    if (v.stalled)
        gfx_.text("In den letzten fünf Seiten passte kein Spiel zum Filter – Quadrat sucht weiter", kGridX,
                  top + ((v.count + kColumns - 1) / kColumns) * kRowH + 10, 21, ink::warn, Weight::Bold);
    gfx_.set_clip(nullptr);
}

void App::draw_itch_detail()
{
    ItchUi &ui = *itch_;
    const itch::Entry &e = ui.details ? ui.details->entry : ui.entry;
    const Game &g = e.game;
    const float a = std::min(1.0f, ui.anim * 1.6f);
    gfx_.fill({0, 0, kWidth, kHeight}, {5, 7, 20, static_cast<std::uint8_t>(255 * std::min(1.0f, ui.anim * 2))});
    const float offset = (1 - ui.anim) * 50 - ui.detail_scroll;
    // Cover, as itch.io has it.
    const Rect cover{100, offset + 150, 440, 349};
    gfx_.glow(cover, 28, ink::itch.with_alpha(0.3f * a), 30);
    if (const Texture *t = images_->get(g.cover_url, 440, 349, 28))
        gfx_.image(*t, cover, a);
    else
        draw_missing_cover(g.title, cover, 28, !g.cover_url.empty() && !images_->failed(g.cover_url));
    // Header.
    const float x = 600, w = kWidth - x - kMargin;
    float y = offset + 150;
    float bx = x;
    const auto badge = [&](const std::string &text, Color fill, Color ink_color) {
        draw_badge(text, bx, y, fill, ink_color);
        bx += gfx_.measure(text, 17, Weight::Bold) + 34;
    };
    badge("itch.io", ink::itch.with_alpha(0.9f), {20, 6, 6});
    badge(g.price, {255, 255, 255, 40}, ink::text);
    if (ui.details && ui.details->key_id)
        badge("In deinem Konto", ink::ok.with_alpha(0.9f), {0, 40, 25});
    if (g.adult)
        badge("Ab 18", ink::bad.with_alpha(0.9f), {40, 0, 0});
    y += 46;
    gfx_.text(g.title, x, y, 54, ink::text, Weight::Bold, Align::Left, w);
    y += 74;
    gfx_.text(g.developer, x, y, 25, ink::dim, Weight::Regular, Align::Left, w);
    y += 50;
    // Facts: only what an interface stated.
    std::vector<std::pair<std::string, std::string>> facts;
    facts.push_back({"Plattformen", platforms_text(e.platforms)});
    if (const itch::Engine *engine = itch::engine_by_id(e.engine))
        facts.push_back({"Engine", engine->name});
    if (!g.genres.empty())
        facts.push_back({"Genre", g.genres.front()});
    if (!g.released.empty())
        facts.push_back({"Veröffentlicht", short_date(g.released)});
    if (!g.updated.empty())
        facts.push_back({"Aktualisiert", short_date(g.updated)});
    if (ui.details && ui.details->page.rating >= 0)
    {
        char rating[48];
        std::snprintf(rating, sizeof rating, "%.1f / 5", ui.details->page.rating);
        std::string text = rating;
        if (ui.details->page.rating_count > 0)
            text += " (" + std::to_string(ui.details->page.rating_count) + ")";
        facts.push_back({"Bewertung", text});
    }
    float fx = x;
    for (const auto &[k, v] : facts)
    {
        const float fw = std::max(150.0f, std::min(330.0f, gfx_.measure(v, 21, Weight::Bold) + 44));
        if (fx + fw > kWidth - kMargin)
            break;
        gfx_.text(k, fx, y, 16, ink::muted);
        gfx_.text(v, fx, y + 22, 21, ink::text, Weight::Bold, Align::Left, fw - 20);
        fx += fw;
    }
    y += 76;
    // Compatibility with Akeno, and why.
    const std::string state = profile_for(g) ? "In deiner Akeno-Bibliothek" : itch::fit_label(e.verdict.fit);
    draw_badge(state, x, y, (profile_for(g) ? ink::ok : fit_color(e.verdict.fit)).with_alpha(0.92f), {10, 12, 24});
    const float lx = x + gfx_.measure(state, 17, Weight::Bold) + 46;
    const float note_h = gfx_.paragraph(e.verdict.reason, {lx, y + 2, kWidth - lx - kMargin, 80}, 18, ink::dim, 3);
    y += std::max(48.0f, note_h + 18);
    // Actions (same order as itch_press).
    std::vector<std::string> labels;
    const bool paid = ui.details ? ui.details->paid : !g.free;
    if (profile_for(g))
        labels.push_back("Spielen");
    if (itch::fit_installable(e.verdict.fit))
        labels.push_back(itch_key_.empty() ? "itch.io-Konto verbinden"
                         : paid            ? "Kauf erforderlich (QR)"
                         : profile_for(g)  ? "Neu installieren"
                                           : "Installieren");
    else if (paid)
        labels.push_back("Auf itch.io kaufen (QR)");
    labels.push_back("Store-Seite (QR)");
    float ax = x;
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const float bw = std::max(220.0f, gfx_.measure(labels[i], 24, Weight::Bold) + 70);
        draw_button(labels[i], {ax, y, bw, 62}, static_cast<int>(i) == ui.button, i == 0);
        ax += bw + 20;
    }
    y += 96;
    if (ui.details && ui.details->loading)
        gfx_.text("Details werden von itch.io geladen …", x, y, 20, ink::accent2, Weight::Bold);
    else if (ui.details && !ui.details->error.empty())
        gfx_.text(ui.details->error, x, y, 19, ink::warn, Weight::Regular, Align::Left, w);
    y += 40;
    // Text from the feed or the API (itch.io's long page text is not part of any interface).
    if (!g.description.empty())
        y += gfx_.paragraph(g.description, {x, y, w, 400}, 22, ink::text.with_alpha(0.9f), 8) + 24;
    // Files: names, sizes, platforms, versions (official API, with the player's key).
    gfx_.text("Dateien & Versionen", x, y, 25, ink::text, Weight::Bold);
    y += 42;
    if (!ui.details || ui.details->loading)
        gfx_.text("…", x, y, 20, ink::muted);
    else if (!ui.details->uploads_loaded)
        gfx_.paragraph(itch_key_.empty() ? "Dateien, Größen und Versionen zeigt itch.io nur über die offizielle API, also "
                                           "mit deinem itch.io-Konto (Einstellungen → itch.io-Konto)."
                                         : ui.details->uploads_error,
                       {x, y, w, 60}, 19, ink::muted, 2);
    else if (ui.details->uploads.empty())
        gfx_.text("itch.io nennt keine Dateien für dieses Spiel.", x, y, 19, ink::muted);
    else
    {
        std::string why;
        const itch::Upload *chosen = itch::pick_upload(ui.details->uploads, e.verdict.runtime, why, !ui.details->paid);
        for (const itch::Upload &u : ui.details->uploads)
        {
            if (y > kHeight + 40)
                break;
            const bool pick = chosen && chosen->id == u.id;
            const Rect row{x, y, w, 56};
            gfx_.rounded(row, 16, pick ? ink::panel_hi : ink::panel);
            std::string name = u.display_name.empty() ? u.filename : u.display_name;
            if (u.demo)
                name += " (Demo)";
            gfx_.text(name, row.x + 20, row.y + 15, 20, ink::text, Weight::Bold, Align::Left, w * 0.45f);
            itch::Platforms p = u.platforms;
            std::string info = u.type == "default" ? platforms_text(p) : u.type == "html" ? "Browser (HTML5)" : u.type;
            if (u.size)
                info += " · " + format_bytes(u.size);
            if (!u.version.empty())
                info += " · " + u.version;
            if (u.storage == "external")
                info += " · externer Link";
            gfx_.text(info, row.x + w * 0.47f, row.y + 17, 18, ink::dim, Weight::Regular, Align::Left, w * 0.4f);
            if (pick)
                gfx_.text("wird installiert", row.x + row.w - 20, row.y + 17, 18, ink::ok, Weight::Bold, Align::Right);
            y += 64;
        }
    }
    y += 70;
    // What no authorized interface provides.
    if (y < kHeight)
        gfx_.paragraph("Über die offiziellen Schnittstellen nicht erhältlich: Screenshots, lange Beschreibung und "
                           "Bewertungen (nur wenn die data.json der Spielseite sie nennt). Akeno zeigt nur, was itch.io "
                           "angibt.",
                       {x, y, w, 60}, 17, ink::muted, 2);
}

void App::draw_itch_connect()
{
    ItchUi &ui = *itch_;
    const itch::Connect::State &st = ui.login_state;
    gfx_.fill({0, 0, kWidth, kHeight}, {0, 0, 0, 200});
    const Rect panel{kWidth / 2 - 720, 150, 1440, 780};
    gfx_.glow(panel, 32, ink::glow.with_alpha(0.2f), 24);
    gfx_.rounded(panel, 32, ink::panel_hi);
    const Rect code{panel.x + 60, panel.y + 120, 480, 480};
    gfx_.rounded(code, 24, {255, 255, 255, 255});
    if (ui.qr)
        gfx_.image(ui.qr, {code.x + 20, code.y + 20, code.w - 40, code.h - 40});
    else
        gfx_.text(st.phase == itch::Connect::Phase::Failed ? "Kein QR-Code" : "…", code.x + code.w / 2,
                  code.y + code.h / 2 - 20, 30, {60, 60, 80}, Weight::Bold, Align::Center);
    const float x = panel.x + 600, w = panel.x + panel.w - 60 - x;
    float y = panel.y + 56;
    gfx_.text(ui.device ? "Bei itch.io per QR-Code anmelden" : "itch.io mit dem Handy verbinden", panel.x + 60, y - 6, 34,
              ink::text, Weight::Bold);
    y = panel.y + 130;
    if (!ui.device && !st.pin.empty())
    {
        gfx_.text("PIN", x, y, 20, ink::muted);
        gfx_.text(st.pin.substr(0, 3) + " " + st.pin.substr(3), x, y + 28, 64, ink::text, Weight::Bold);
        y += 120;
        gfx_.text(st.qr.substr(0, st.qr.find('#')), x, y, 24, ink::accent2, Weight::Bold, Align::Left, w);
        y += 50;
    }
    if (ui.device && !st.user_code.empty())
    {
        gfx_.text("Code auf itch.io", x, y, 20, ink::muted);
        gfx_.text(st.user_code, x, y + 28, 64, ink::text, Weight::Bold);
        y += 130;
    }
    const Color state_color = st.phase == itch::Connect::Phase::Failed ? ink::bad
                              : st.phase == itch::Connect::Phase::Done ? ink::ok
                                                                       : ink::dim;
    y += gfx_.paragraph(st.message, {x, y, w, 150}, 23, state_color, 5) + 24;
    if (st.phase == itch::Connect::Phase::Waiting && st.seconds_left > 0)
    {
        gfx_.text("Noch " + format_duration(static_cast<std::uint64_t>(st.seconds_left)) + " geöffnet", x, y, 19,
                  ink::muted);
        y += 40;
    }
    gfx_.paragraph(ui.device
                       ? "itch.io zeigt auf dem Handy, welche Rechte Akeno erhält (Profil, deine Käufe, Downloads). "
                         "Der Schlüssel bleibt auf der Konsole und geht nur an api.itch.io."
                       : "Die Seite läuft auf dieser PS5, nur solange dieser Bildschirm offen ist, und nimmt Eingaben nur "
                         "mit der PIN an (nach fünf falschen PINs ist sie gesperrt). Akeno prüft jeden Schlüssel bei "
                         "itch.io, bevor es ihn speichert.",
                   {x, panel.y + panel.h - 170, w, 130}, 18, ink::muted, 5);
}

void App::draw_itch_overlays()
{
    if (!itch_)
        return;
    if (itch_->detail)
        draw_itch_detail();
    if (itch_->connect)
        draw_itch_connect();
}

void App::open_itch_for_test(int step)
{
    if (step == 0)
    {
        itch_enter();
        itch_->focus = ItchUi::Focus::Grid;
        fade_ = 1;
    }
    else if (step == 1)
    {
        for (const auto &entry : itch_->view.entries)
            if (entry)
            {
                itch_open_detail(*entry);
                itch_->anim = 1;
                return;
            }
    }
    else if (step == 2)
    {
        itch_->detail = false;
        itch_connect(false);
    }
}

} // namespace akeno::ui
