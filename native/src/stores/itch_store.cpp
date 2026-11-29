// Akeno Gaming Hub - itch.io store: parsers, compatibility, paging, rate limits, disk cache.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "stores/itch_store.hpp"

#include "core/tar.hpp"

#include "core/fs.hpp"
#include "core/json.hpp"
#include "core/util.hpp"
#include "runtime/runtimes.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fcntl.h>
#include <set>
#include <unistd.h>

namespace akeno::itch
{
namespace
{

bool integrated_default(const std::string &runtime) { return runtime_integrated(runtime); }

std::string runtime_display(const std::string &id)
{
    const RuntimeInfo *info = runtime_by_id(id);
    return info ? info->name : id;
}

// Text of the first <tag>...</tag> inside `block`, CDATA unwrapped, entities decoded.
std::string xml_text(std::string_view block, std::string_view tag)
{
    const std::string open = "<" + std::string(tag) + ">", close = "</" + std::string(tag) + ">";
    const std::size_t start = block.find(open);
    if (start == std::string_view::npos)
        return {};
    const std::size_t end = block.find(close, start + open.size());
    if (end == std::string_view::npos)
        return {};
    std::string_view text = block.substr(start + open.size(), end - start - open.size());
    if (starts_with(text, "<![CDATA[") && ends_with(text, "]]>"))
        return std::string(text.substr(9, text.size() - 12));
    return decode_entities(text);
}

bool restricted_words(std::string_view text)
{
    static const char *words[] = {"nsfw", "18+", "adult", "hentai", "erotic", "porn", "explicit", "lewd", "sexual"};
    for (const char *word : words)
        if (contains_folded(text, word))
            return true;
    return false;
}

// itch.io's genre names (the brackets in a feed title) and Akeno's tag and German label.
struct Genre
{
    const char *itch, *tag, *label;
};
const Genre kGenres[] = {
    {"Action", "action", "Action"},
    {"Adventure", "adventure", "Abenteuer"},
    {"Card Game", "card-game", "Kartenspiel"},
    {"Educational", "educational", "Lernspiel"},
    {"Fighting", "fighting", "Kampfspiel"},
    {"Interactive Fiction", "interactive-fiction", "Interaktive Geschichte"},
    {"Platformer", "platformer", "Jump'n'Run"},
    {"Puzzle", "puzzle", "Rätsel"},
    {"Racing", "racing", "Rennspiel"},
    {"Rhythm", "rhythm", "Rhythmus"},
    {"Role Playing", "rpg", "Rollenspiel"},
    {"Shooter", "shooter", "Shooter"},
    {"Simulation", "simulation", "Simulation"},
    {"Sports", "sports", "Sport"},
    {"Strategy", "strategy", "Strategie"},
    {"Survival", "survival", "Survival"},
    {"Visual Novel", "visual-novel", "Visual Novel"},
    {"Other", "other", "Sonstiges"},
};

// A price text from itch.io: "$7.49", "14.99€", "$0.00".
bool zero_price(const std::string &price)
{
    bool digit = false;
    for (char c : price)
    {
        if (c >= '1' && c <= '9')
            return false;
        digit |= c == '0';
    }
    return digit;
}

} // namespace

// "$3.39" + "USD" -> "$3.39 USD"; a code already in the text or an odd code is not repeated.
std::string price_with_currency(const std::string &price, const std::string &currency)
{
    if (currency.size() != 3 || price.empty())
        return price;
    for (char c : currency)
        if (c < 'A' || c > 'Z')
            return price;
    if (price.find(currency) != std::string::npos)
        return price;
    return price + " " + currency;
}

namespace
{

// The API states prices in cents but no currency: Akeno shows the amount only.
std::string cents_text(std::int64_t cents)
{
    char text[40];
    std::snprintf(text, sizeof text, "ab %lld,%02lld", static_cast<long long>(cents / 100),
                  static_cast<long long>(cents % 100));
    return text;
}

void platform_traits(const json::Value &traits, Platforms &p)
{
    traits.each([&](json::Value trait) {
        const std::string t = trait.str();
        p.windows |= t == "p_windows";
        p.linux |= t == "p_linux";
        p.osx |= t == "p_osx";
        p.android |= t == "p_android";
    });
}

void platform_fields(const json::Value &object, Platforms &p)
{
    // v2: traits; older answers: p_windows booleans; go-itchio's normalized form: platforms{}.
    platform_traits(object["traits"], p);
    p.windows |= object["p_windows"].boolean(false);
    p.linux |= object["p_linux"].boolean(false);
    p.osx |= object["p_osx"].boolean(false);
    p.android |= object["p_android"].boolean(false);
    const json::Value platforms = object["platforms"];
    if (platforms.is_object())
    {
        p.windows |= platforms["windows"].valid() && !platforms["windows"].is_null();
        p.linux |= platforms["linux"].valid() && !platforms["linux"].is_null();
        p.osx |= platforms["osx"].valid() && !platforms["osx"].is_null();
    }
}

std::string api_error(const json::Document &doc)
{
    const std::string reason = sanitize_text(doc.root()["errors"].at(0).str(), 200);
    if (!reason.empty())
        return "itch.io: " + reason;
    return doc.ok() ? "itch.io antwortete unerwartet" : doc.error();
}

} // namespace

std::string tag_slug(std::string_view text)
{
    std::string out;
    for (unsigned char c : text)
    {
        if (std::isalnum(c))
            out += static_cast<char>(std::tolower(c));
        else if (!out.empty() && out.back() != '-')
            out += '-';
    }
    while (!out.empty() && out.back() == '-')
        out.pop_back();
    return out.substr(0, 60);
}

// ---------------------------------------------------------------------------------------
// Compatibility

const char *fit_label(Fit fit)
{
    switch (fit)
    {
    case Fit::Direct:
        return "Direkt installierbar";
    case Fit::NeedsRuntime:
        return "Kompatible Runtime erforderlich";
    case Fit::Experimental:
        return "Experimentell";
    case Fit::Untested:
        return "Noch nicht getestet";
    case Fit::Incompatible:
        return "Derzeit nicht kompatibel";
    }
    return "";
}

const char *fit_key(Fit fit)
{
    switch (fit)
    {
    case Fit::Direct:
        return "direct";
    case Fit::NeedsRuntime:
        return "runtime";
    case Fit::Experimental:
        return "experimental";
    case Fit::Untested:
        return "untested";
    case Fit::Incompatible:
        return "incompatible";
    }
    return "";
}

bool fit_installable(Fit fit) { return fit == Fit::Direct || fit == Fit::Experimental || fit == Fit::Untested; }

const std::vector<Engine> &engines()
{
    // Feed slugs measured against itch.io: made-with-unity, made-with-rpg-maker and the
    // rpg-maker-2000/2003 tags answer; the others follow itch.io's naming of its engine pages.
    static const std::vector<Engine> list = {
        {"rpgmaker2k", "RPG Maker 2000/2003", "rpg-maker-2003", true},
        {"rpgmaker2000", "RPG Maker 2000", "rpg-maker-2000", true},
        {"rpgmaker", "RPG Maker (alle)", "rpg-maker"},
        {"rpgmakermv", "RPG Maker MV/MZ", "rpg-maker-mv", true},
        {"unity", "Unity", "unity"},
        {"godot", "Godot", "godot"},
        {"renpy", "Ren'Py", "renpy"},
        {"gamemaker", "GameMaker", "gamemaker"},
        {"construct", "Construct", "construct"},
        {"twine", "Twine", "twine"},
        {"pico8", "PICO-8", "pico-8"},
        {"bitsy", "Bitsy", "bitsy"},
        {"love", "LÖVE", "love2d"},
        {"phaser", "Phaser (HTML5)", "phaser"},
        {"java", "Java / libGDX", "libgdx"},
        {"unreal", "Unreal Engine", "unreal-engine"},
    };
    return list;
}

const Engine *engine_by_id(const std::string &id)
{
    for (const Engine &engine : engines())
        if (id == engine.id)
            return &engine;
    return nullptr;
}

Verdict derive_fit(const Platforms &listed, const std::string &engine_id, const std::vector<Upload> *uploads,
                   IntegratedFn integrated)
{
    if (!integrated)
        integrated = integrated_default;
    std::string engine = engine_id == "rpgmaker2000" ? "rpgmaker2k" : engine_id;
    // With the file list the files decide which platforms really have something to unpack.
    Platforms p = listed;
    bool any_zip = false, any_hosted = false;
    if (uploads)
    {
        p = Platforms();
        for (const Upload &u : *uploads)
        {
            if (u.storage == "external" || u.preorder)
                continue;
            any_hosted = true;
            // --- Windows runtime: a Windows .exe (portable program or silent installer) counts too
            if (u.windows_exe() && (u.type == "default" || u.type == "unity"))
            {
                any_zip = true;
                p.windows = true;
                continue;
            }
            if (!u.zip())
                continue;
            if (u.type == "html")
                p.html = true;
            else if (u.type == "default" || u.type == "unity" || u.type == "java")
            {
                any_zip = true;
                p.windows |= u.platforms.windows;
                p.linux |= u.platforms.linux;
                p.osx |= u.platforms.osx;
                // A ZIP without platform traits is still a file Akeno can look into.
                if (!u.platforms.windows && !u.platforms.linux && !u.platforms.osx)
                    p.windows = true;
            }
        }
        any_zip |= p.html;
        if (!any_zip)
        {
            Verdict v{Fit::Incompatible, "", ""};
            v.reason = uploads->empty() ? "itch.io bietet für dieses Spiel keine Dateien zum Herunterladen an."
                       : any_hosted     ? "Akeno entpackt ZIP-Archive; dieses Spiel bietet nur andere Formate "
                                          "(Installer, RAR, 7z, APK oder einzelne Programme)."
                                        : "Die Dateien liegen auf einer fremden Seite; Akeno lädt nur von itch.io.";
            return v;
        }
    }

    struct Route
    {
        std::string runtime;
        bool certain;
    };
    std::vector<Route> routes;
    const auto add = [&](const std::string &runtime, bool certain) {
        for (const Route &r : routes)
            if (r.runtime == runtime)
                return;
        routes.push_back({runtime, certain});
    };
    const bool desktop = p.windows || p.linux || p.osx;
    if (engine == "rpgmaker2k")
    {
        if (p.windows)
            add("easyrpg", true);
    }
    else if (engine == "rpgmaker")
    {
        // 2000/2003 run in EasyRPG, MV/MZ in the HTML5 runtime, XP/VX/VX Ace need Windows.
        if (p.windows)
            add("easyrpg", false);
        if (p.html)
            add("html5", true);
        if (p.windows)
            add("windows", true);
    }
    else if (engine == "rpgmakermv")
    {
        if (p.html || desktop) // desktop builds carry the same www/ folder
            add("html5", true);
    }
    else if (engine == "construct" || engine == "twine" || engine == "pico8" || engine == "bitsy" || engine == "phaser")
    {
        if (p.html)
            add("html5", true);
        if (p.windows)
            add("windows", true);
    }
    else if (engine == "renpy")
    {
        if (desktop)
            add("renpy", true);
        if (p.html)
            add("html5", true);
    }
    else if (engine == "godot")
    {
        if (p.windows || p.linux)
            add("godot", true);
        if (p.html)
            add("html5", true);
    }
    else if (engine == "java")
    {
        if (desktop)
            add("java", true);
        if (p.html)
            add("html5", true);
    }
    else if (!engine.empty())
    {
        // Unity, GameMaker, LÖVE, Unreal ...: the platform build decides.
        if (p.html)
            add("html5", true);
        if (p.windows)
            add("windows", true);
        if (p.linux)
            add("linux", true);
    }
    else
    {
        if (p.html)
            add("html5", true);
        if (p.linux && !p.windows)
            add("linux", true);
    }

    for (const Route &r : routes)
        if (r.certain && integrated(r.runtime))
            return {Fit::Direct, r.runtime,
                    "Läuft in Akeno mit " + runtime_display(r.runtime) +
                        ". Akeno prüft die Engine nach dem Download; auf der PS5 noch nicht getestet."};
    for (const Route &r : routes)
        if (!r.certain && integrated(r.runtime))
            return {Fit::Experimental, r.runtime,
                    "Mit RPG Maker gemacht: Versionen 2000/2003 spielt Akeno mit " + runtime_display(r.runtime) +
                        ", MV/MZ und XP/VX brauchen andere Runtimes. Die Dateien entscheiden nach dem Download."};
    if (engine.empty() && p.windows)
        return {Fit::Untested, "",
                "Engine unbekannt – wird bei der Installation analysiert. Akeno lädt die Windows-Dateien, erkennt die "
                "Engine und installiert nur, was eine eingebaute Runtime spielt (derzeit RPG Maker 2000/2003)."};
    for (const Route &r : routes)
        if (r.certain)
        {
            const RuntimeInfo *info = runtime_by_id(r.runtime);
            return {Fit::NeedsRuntime, r.runtime,
                    "Braucht Akenos Runtime „" + runtime_display(r.runtime) + "“" +
                        (info ? std::string(" – ") + info->detail : std::string(" (noch nicht vorgesehen)")) +
                        ". Sobald sie eingebaut ist, wird das Spiel hier automatisch installierbar."};
        }
    if (!routes.empty())
        return {Fit::NeedsRuntime, routes.front().runtime,
                "Braucht Akenos Runtime „" + runtime_display(routes.front().runtime) + "“ (noch nicht eingebaut)."};
    Verdict v{Fit::Incompatible, "", ""};
    if (p.osx || p.android)
        v.reason = std::string("Nur für ") + (p.osx && p.android ? "macOS und Android" : p.osx ? "macOS" : "Android") +
                   " erhältlich – dafür ist keine Akeno-Runtime vorgesehen.";
    else
        v.reason = "itch.io nennt keine Plattform mit herunterladbaren Dateien.";
    return v;
}

// ---------------------------------------------------------------------------------------
// Feeds

std::string feed_url(const Query &q, int page)
{
    // The order itch.io keeps without a redirect (measured): sort, platform, genre, made-with,
    // tag, price ("store" after platform and made-with, e.g. newest/platform-windows/store).
    std::string path = "https://itch.io/games";
    const auto part = [&](const std::string &segment) {
        if (!segment.empty())
            path += "/" + segment;
    };
    part(q.sort);
    if (!q.platform.empty())
        part("platform-" + q.platform);
    if (!q.genre.empty())
        part("genre-" + q.genre);
    std::string tag = q.tag;
    if (const Engine *engine = engine_by_id(q.engine))
    {
        if (engine->tag)
            tag = tag.empty() ? engine->slug : tag; // one tag per address
        else
            part(std::string("made-with-") + engine->slug);
    }
    if (!tag.empty())
        part("tag-" + tag);
    if (q.price == "free")
        part("free");
    else if (q.price == "paid")
        part("store");
    else if (q.price == "on-sale")
        part("on-sale");
    path += ".xml";
    if (page > 0)
        path += "?page=" + std::to_string(page + 1);
    return path;
}

std::string query_key(const Query &q)
{
    return "s=" + q.sort + ";p=" + q.platform + ";g=" + q.genre + ";e=" + q.engine + ";t=" + q.tag + ";$=" + q.price;
}

std::string game_id_for(const std::string &link)
{
    const std::size_t at = link.find(".itch.io/");
    if (at == std::string::npos)
        return {};
    return "itch:" + lower(host_of(link)) + "/" + link.substr(at + 9);
}

std::string profile_for(const std::string &link)
{
    const std::size_t at = link.find(".itch.io/");
    const std::string host = host_of(link);
    if (at == std::string::npos || host.size() < 9)
        return {};
    std::string slug = lower(host.substr(0, host.size() - 8) + "-" + link.substr(at + 9));
    for (char &c : slug)
        if (!std::isalnum(static_cast<unsigned char>(c)))
            c = '-';
    std::string profile = "itch-" + slug.substr(0, 56);
    while (!profile.empty() && profile.back() == '-')
        profile.pop_back();
    return profile;
}

void apply_verdict(Entry &e)
{
    Game &g = e.game;
    const Verdict &v = e.verdict;
    g.compat_note = v.reason;
    g.target_runtime = v.runtime;
    if (v.runtime == "easyrpg")
        g.engine_hint = "rpgmaker2k";
    if (fit_installable(v.fit))
    {
        // A game for Akeno's own library: downloaded, its engine detected, played inside Akeno.
        g.runtime = "akeno";
        g.access = Access::Install;
        g.kind = "game";
        g.profile = profile_for(g.page_url);
        g.compat = v.fit == Fit::Untested ? Compat::Untested : Compat::Experimental;
    }
    else if (v.fit == Fit::NeedsRuntime)
    {
        g.runtime = v.runtime == "html5" ? "web" : v.runtime;
        g.access = Access::Runtime;
        g.compat = Compat::Untested;
        if (v.runtime == "html5")
            g.launch_url = g.page_url;
    }
    else
    {
        g.runtime = e.platforms.windows ? "windows" : "pc";
        g.access = Access::External;
        g.compat = Compat::Incompatible;
    }
}

bool parse_feed(std::string_view rss, bool allow_adult, const std::string &engine, FeedPage &out, std::string &error,
                IntegratedFn integrated)
{
    if (rss.find("<rss") == std::string_view::npos || rss.find("<!DOCTYPE") != std::string_view::npos ||
        rss.find("<!ENTITY") != std::string_view::npos)
    {
        error = "Der itch.io-Feed hat ein unerwartetes Format";
        return false;
    }
    std::size_t at = 0;
    std::set<std::string> seen;
    while ((at = rss.find("<item>", at)) != std::string_view::npos && out.items < 500)
    {
        const std::size_t end = rss.find("</item>", at);
        if (end == std::string_view::npos)
            break;
        const std::string_view item = rss.substr(at, end - at);
        at = end;
        ++out.items;
        const std::string link = trim(xml_text(item, "link"));
        if (!is_https_url(link) || !ends_with(host_of(link), ".itch.io") || link.find(".itch.io/") == std::string::npos ||
            !seen.insert(link).second)
            continue;
        const std::string raw_title = xml_text(item, "title");
        std::string title = trim(xml_text(item, "plainTitle"));
        if (title.empty())
            title = raw_title;
        const std::string description = strip_html(xml_text(item, "description"));
        const bool adult = restricted_words(raw_title) || restricted_words(description);
        if (adult && !allow_adult)
        {
            ++out.hidden;
            continue;
        }
        Entry e;
        Game &g = e.game;
        g.provider = "itch";
        g.provider_label = "itch.io";
        g.id = game_id_for(link);
        g.title = sanitize_text(title, 160);
        const std::string host = host_of(link);
        g.developer = sanitize_text(host.substr(0, host.size() - 8), 120);
        g.description = sanitize_text(description, 2000);
        g.icon_url = trim(xml_text(item, "imageurl"));
        if (!is_https_url(g.icon_url))
            g.icon_url.clear();
        g.cover_url = g.icon_url;
        g.page_url = link;
        g.adult = adult;
        g.kind = "game";
        g.released = xml_text(item, "createDate");
        if (g.released.empty())
            g.released = xml_text(item, "pubDate");
        g.updated = xml_text(item, "updateDate");
        // Price, as itch.io writes it ("$7.49", "14.99€"); [Free] and $0.00 are free.
        const std::string price = sanitize_text(trim(xml_text(item, "price")), 24);
        const bool free_bracket = raw_title.find("[Free]") != std::string::npos;
        g.free = free_bracket || price.empty() || zero_price(price);
        // The feed names the currency (<currency>USD</currency>) and, during a sale, the full price.
        const std::string currency = sanitize_text(trim(xml_text(item, "currency")), 3);
        g.price = g.free ? "Kostenlos" : price_with_currency(price, currency);
        const std::string discount = trim(xml_text(item, "discountpercent"));
        if (!g.free && !discount.empty() && discount != "0")
        {
            g.price += " (−" + sanitize_text(discount, 4) + " %";
            const std::string full = sanitize_text(trim(xml_text(item, "fullPrice")), 24);
            if (!full.empty() && full != price)
                g.price += ", statt " + full;
            g.price += ")";
            g.tags.push_back("sale");
        }
        g.tags.push_back(g.free ? "free" : "paid");
        g.tags.push_back("indie");
        // Genre from the title's brackets.
        for (const Genre &genre : kGenres)
            if (raw_title.find(std::string("[") + genre.itch + "]") != std::string::npos)
            {
                g.tags.push_back(genre.tag);
                g.genres.push_back(genre.label);
            }
        if (g.has_tag("visual-novel"))
            g.tags.push_back("vn");
        if (contains_folded(raw_title, "fan game") || contains_folded(raw_title, "fangame"))
            g.tags.push_back("fan");
        const std::string platforms = xml_text(item, "platforms");
        e.platforms.windows = platforms.find("<windows>yes</windows>") != std::string::npos;
        e.platforms.linux = platforms.find("<linux>yes</linux>") != std::string::npos;
        e.platforms.osx = platforms.find("<osx>yes</osx>") != std::string::npos;
        e.platforms.android = platforms.find("<android>yes</android>") != std::string::npos;
        e.platforms.html = platforms.find("<html>yes</html>") != std::string::npos;
        if (e.platforms.html)
            g.tags.push_back("browser");
        if (e.platforms.windows)
            g.tags.push_back("windows");
        if (e.platforms.linux)
            g.tags.push_back("linux");
        e.engine = engine;
        if (!engine.empty() && (engine == "rpgmaker2k" || engine == "rpgmaker2000" || engine == "rpgmaker"))
            g.tags.push_back("rpgmaker");
        e.verdict = derive_fit(e.platforms, engine, nullptr, integrated);
        apply_verdict(e);
        out.entries.push_back(std::move(e));
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// data.json and the API

bool parse_data_json(std::string_view text, PageData &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 1024 * 1024);
    const json::Value root = doc.root();
    out.id = root["id"].integer(-1);
    if (!root.is_object() || out.id <= 0)
    {
        error = root["errors"].is_array() ? api_error(doc) : doc.ok() ? "itch.io nannte keine Spiel-ID" : doc.error();
        return false;
    }
    // Only id is dependable; every other field is read when present and never guessed.
    out.title = sanitize_text(root.str("title"), 160);
    out.cover = root.str("cover_image");
    if (!is_https_url(out.cover))
        out.cover.clear();
    out.price = sanitize_text(root.str("price"), 24);
    out.original_price = sanitize_text(root.str("original_price"), 24);
    root["authors"].each([&](json::Value a) {
        const std::string name = sanitize_text(a.is_string() ? a.str() : a.str("name"), 80);
        if (!name.empty() && out.authors.size() < 8)
            out.authors.push_back(name);
    });
    root["tags"].each([&](json::Value t) {
        const std::string name = sanitize_text(t.is_string() ? t.str() : t.str("name"), 40);
        if (!name.empty() && out.tags.size() < 24)
            out.tags.push_back(name);
    });
    root["screenshots"].each([&](json::Value s) {
        const std::string url = s.is_string() ? s.str() : s.str("url");
        if (is_https_url(url) && out.screenshots.size() < 8)
            out.screenshots.push_back(url);
    });
    const json::Value rating = root["rating"];
    if (rating.is_object())
    {
        out.rating = rating["average"].number(rating["average_rating"].number(-1));
        out.rating_count = rating["count"].integer(rating["rating_count"].integer(-1));
    }
    else if (rating.is_number())
        out.rating = rating.number(-1);
    if (out.rating > 5 || out.rating < 0)
        out.rating = -1;
    return true;
}

namespace
{
void read_api_game(const json::Value &g, ApiGame &out)
{
    out.id = g["id"].integer(0);
    out.title = sanitize_text(g.str("title"), 160);
    out.url = g.str("url");
    out.cover = g.str("cover_url", g.str("still_cover_url"));
    if (!is_https_url(out.cover))
        out.cover.clear();
    out.short_text = sanitize_text(g.str("short_text"), 600);
    out.classification = sanitize_text(g.str("classification", "game"), 30);
    out.type = sanitize_text(g.str("type", "default"), 20);
    out.published = sanitize_text(g.str("published_at"), 40);
    out.min_price = g["min_price"].is_number() ? g["min_price"].integer(0) : -1;
    out.can_be_bought = g["can_be_bought"].boolean(false);
    out.has_demo = g["has_demo"].boolean(false);
    g["traits"].each([&](json::Value t) {
        out.can_be_bought |= t.str() == "can_be_bought";
        out.has_demo |= t.str() == "has_demo";
    });
    platform_fields(g, out.platforms);
    out.platforms.html |= out.type == "html";
    const json::Value user = g["user"];
    out.developer = sanitize_text(user.str("display_name", user.str("username")), 120);
    const json::Value sale = g["sale"];
    if (sale.is_object())
    {
        out.sale_rate = sale["rate"].number(0);
        out.sale_end = sanitize_text(sale.str("end_date"), 40);
    }
}
} // namespace

bool parse_api_game(std::string_view text, ApiGame &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 2 * 1024 * 1024);
    const json::Value game = doc.root()["game"];
    if (!game.is_object() || game["id"].integer(0) <= 0)
    {
        error = api_error(doc);
        return false;
    }
    read_api_game(game, out);
    return true;
}

bool parse_search(std::string_view text, std::vector<ApiGame> &out, std::int64_t *per_page, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 4 * 1024 * 1024);
    const json::Value games = doc.root()["games"];
    if (!games.is_array())
    {
        error = api_error(doc);
        return false;
    }
    if (per_page)
        *per_page = doc.root()["per_page"].integer(0);
    games.each([&](json::Value g) {
        ApiGame game;
        read_api_game(g, game);
        if (game.id > 0 && is_https_url(game.url) && ends_with(host_of(game.url), ".itch.io"))
            out.push_back(std::move(game));
    });
    return true;
}

Entry entry_from_api(const ApiGame &a, bool allow_adult, IntegratedFn integrated)
{
    (void)allow_adult; // the API's search hides adult games unless the account opted in on itch.io
    Entry e;
    Game &g = e.game;
    g.provider = "itch";
    g.provider_label = "itch.io";
    g.id = game_id_for(a.url);
    g.itch_game_id = std::to_string(a.id);
    g.title = a.title;
    g.developer = a.developer;
    if (g.developer.empty())
    {
        const std::string host = host_of(a.url);
        g.developer = host.size() > 8 ? host.substr(0, host.size() - 8) : host;
    }
    g.description = a.short_text;
    g.icon_url = g.cover_url = a.cover;
    g.page_url = a.url;
    g.kind = a.classification == "game" ? "game" : a.classification;
    g.released = a.published;
    g.free = a.min_price <= 0;
    g.price = g.free ? "Kostenlos" : cents_text(a.min_price);
    if (a.sale_rate > 0 && !g.free)
    {
        g.price += " (−" + std::to_string(static_cast<int>(a.sale_rate)) + " %)";
        g.tags.push_back("sale");
    }
    g.tags.push_back(g.free ? "free" : "paid");
    g.tags.push_back("indie");
    e.platforms = a.platforms;
    if (e.platforms.html)
        g.tags.push_back("browser");
    e.verdict = derive_fit(e.platforms, "", nullptr, integrated);
    apply_verdict(e);
    return e;
}

Entry entry_from_owned(const OwnedKey &key, IntegratedFn integrated)
{
    ApiGame a;
    a.id = key.game_id;
    a.title = key.title;
    a.url = key.url;
    a.cover = is_https_url(key.cover) ? key.cover : "";
    a.min_price = 0; // owned: downloadable with the key
    a.platforms = key.platforms;
    Entry e = entry_from_api(a, true, integrated);
    e.game.itch_key_id = std::to_string(key.id);
    e.game.price = "In deinem Konto";
    e.game.tags.push_back("owned");
    return e;
}

// ZIP, .tar, .tar.gz/.tgz: the formats the installer unpacks (core/zip, core/tar). .tar.xz, .7z
// and .rar have no decoder in the build (docs/stores/itch.md, "Formate").
bool Upload::zip() const
{
    return ends_with(lower(filename), ".zip") || tar::format_of(filename) != tar::Format::None;
}
// --- Windows runtime: a single .exe tagged for Windows (a portable game or an NSIS/MSI installer
// the play mode runs silently in the game's Wine prefix).
bool Upload::windows_exe() const { return platforms.windows && ends_with(lower(filename), ".exe"); }

bool parse_uploads(std::string_view text, std::vector<Upload> &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 4 * 1024 * 1024);
    const json::Value uploads = doc.root()["uploads"];
    if (!uploads.is_array())
    {
        error = doc.root()["errors"].is_array() ? api_error(doc)
                : doc.ok()                     ? "itch.io lieferte keine Dateiliste"
                                               : doc.error();
        return false;
    }
    uploads.each([&](json::Value u) {
        Upload up;
        up.id = u["id"].integer(0);
        if (up.id <= 0)
            return;
        up.filename = sanitize_text(u.str("filename"), 200);
        up.display_name = sanitize_text(u.str("display_name"), 200);
        up.type = sanitize_text(u.str("type", "default"), 30);
        up.storage = sanitize_text(u.str("storage", "hosted"), 20);
        up.channel = sanitize_text(u.str("channel_name"), 60);
        up.updated = sanitize_text(u.str("updated_at", u.str("created_at")), 40);
        up.size = static_cast<std::uint64_t>(std::max<std::int64_t>(0, u["size"].integer(0)));
        up.demo = u["demo"].boolean(false);
        up.preorder = u["preorder"].boolean(false);
        u["traits"].each([&](json::Value t) {
            up.demo |= t.str() == "demo";
            up.preorder |= t.str() == "preorder";
        });
        platform_fields(u, up.platforms);
        up.platforms.html = up.type == "html";
        const json::Value build = u["build"];
        up.version = sanitize_text(build.str("user_version", build.str("version")), 40);
        if (up.version.empty() && build["version"].is_number())
            up.version = "Build " + std::to_string(build["version"].integer(0));
        out.push_back(std::move(up));
    });
    return true;
}

const Upload *pick_upload(const std::vector<Upload> &uploads, const std::string &runtime, std::string &reason,
                          bool allow_paid)
{
    const Upload *best = nullptr;
    std::int64_t best_score = 0;
    int zips = 0, demos_only = 0;
    for (const Upload &u : uploads)
    {
        const bool exe = u.windows_exe() && (runtime.empty() || runtime == "windows"); // --- Windows runtime
        if (u.storage == "external" || u.preorder || (!u.zip() && !exe))
            continue;
        const bool launchable = u.type == "default" || u.type == "html" || u.type == "unity" || u.type == "java";
        if (!launchable)
            continue; // soundtracks, books, mods, assets, sources
        ++zips;
        if (!allow_paid && !u.demo)
        {
            ++demos_only;
            continue;
        }
        const bool untagged = !u.platforms.windows && !u.platforms.linux && !u.platforms.osx;
        std::int64_t score = 0;
        if (runtime == "html5")
        {
            if (u.type == "html")
                score = 4;
            else if (u.platforms.windows || untagged)
                score = 1; // RPG Maker MV/MZ desktop builds carry their www/ folder
        }
        else if (runtime == "linux")
            score = u.platforms.linux ? 4 : 0;
        else if (runtime == "renpy" || runtime == "godot" || runtime == "java")
            score = u.platforms.linux ? 4 : u.platforms.windows ? 3 : untagged ? 2 : 0;
        else // easyrpg, windows, or an engine that is analysed after the download
            score = u.type == "html" ? 0 : u.platforms.windows ? 4 : untagged ? 2 : 0;
        if (exe)
            score = 1; // --- Windows runtime: a ZIP of the game is always preferred to an installer
        if (score == 0)
            continue;
        // Full games before demos, then the larger archive.
        const std::int64_t total = (score << 50) + (u.demo ? 0 : (1ll << 49)) + static_cast<std::int64_t>(u.size);
        if (!best || total > best_score)
        {
            best = &u;
            best_score = total;
        }
    }
    if (!best)
        reason = demos_only ? "Das Spiel ist kostenpflichtig und nicht in deinem itch.io-Konto"
                 : zips     ? "Keine Datei passt zu " + (runtime.empty() ? std::string("Windows") : runtime_display(runtime))
                            : "Das Spiel bietet keine ZIP-Datei zum Herunterladen an";
    return best;
}

bool parse_owned_keys(std::string_view text, std::vector<OwnedKey> &out, std::string &error)
{
    const json::Document doc = json::Document::parse(text, 8 * 1024 * 1024);
    const json::Value keys = doc.root()["owned_keys"];
    if (!keys.is_array())
    {
        error = api_error(doc);
        return false;
    }
    keys.each([&](json::Value k) {
        OwnedKey key;
        key.id = k["id"].integer(0);
        key.game_id = k["game_id"].integer(k["game"]["id"].integer(0));
        const json::Value g = k["game"];
        key.title = sanitize_text(g.str("title"), 160);
        key.url = g.str("url");
        key.cover = g.str("cover_url");
        key.min_price = g["min_price"].is_number() ? g["min_price"].integer(0) : -1;
        platform_fields(g, key.platforms);
        key.platforms.html |= g.str("type") == "html";
        if (key.id > 0 && key.game_id > 0)
            out.push_back(std::move(key));
    });
    return true;
}

// ---------------------------------------------------------------------------------------
// Install resolution (installer thread)

bool resolve_install(ProviderContext &context, Game &game, std::string &error)
{
    error.clear();
    if (game.runtime != "akeno")
    {
        error = "Dieses Spiel kann Akeno noch nicht selbst ausführen";
        return false;
    }
    if (context.itch_key.empty())
    {
        error = "Für Downloads von itch.io braucht Akeno dein itch.io-Konto (Einstellungen → itch.io-Konto)";
        return false;
    }
    const std::vector<std::pair<std::string, std::string>> auth = {{"Authorization", "Bearer " + context.itch_key},
                                                                   {"Accept", "application/vnd.itch.v2"}};
    const auto failed = [&](const net::Response &r) {
        if (error.empty())
            error = !r.error.empty() ? r.error
                    : r.status == 401 || r.status == 403
                        ? "itch.io lehnt den Schlüssel ab (HTTP " + std::to_string(r.status) + ")"
                    : r.status == 429 ? "itch.io bremst gerade (HTTP 429) – bitte gleich noch einmal versuchen"
                                      : "itch.io antwortete mit HTTP " + std::to_string(r.status);
        return false;
    };
    if (game.itch_game_id.empty())
    {
        const net::Response page = context.http->get(game.page_url + "/data.json", 1024 * 1024);
        PageData data;
        if (!page.ok() || !parse_data_json(page.body, data, error))
            return failed(page);
        game.itch_game_id = std::to_string(data.id);
    }
    const std::string id = game.itch_game_id;
    // Purchase check: a game with a price needs the player's download key.
    bool paid = !game.free;
    {
        const net::Response info = context.http->get("https://api.itch.io/games/" + id, 2 * 1024 * 1024, nullptr, auth);
        ApiGame api;
        std::string ignored;
        if (info.ok() && parse_api_game(info.body, api, ignored) && api.min_price >= 0)
            paid = api.min_price > 0;
    }
    if (paid && game.itch_key_id.empty())
    {
        const net::Response keys = context.http->get("https://api.itch.io/profile/owned-keys?game_ids=" + id,
                                                     2 * 1024 * 1024, nullptr, auth);
        std::vector<OwnedKey> owned;
        std::string ignored;
        if (keys.ok() && parse_owned_keys(keys.body, owned, ignored))
            for (const OwnedKey &key : owned)
                if (std::to_string(key.game_id) == id)
                    game.itch_key_id = std::to_string(key.id);
    }
    const std::string credentials = game.itch_key_id.empty() ? "" : "?download_key_id=" + url_encode(game.itch_key_id);
    const net::Response list =
        context.http->get("https://api.itch.io/games/" + id + "/uploads" + credentials, 4 * 1024 * 1024, nullptr, auth);
    std::vector<Upload> uploads;
    if (!list.ok() || !parse_uploads(list.body, uploads, error))
        return failed(list);
    const std::string runtime = !game.target_runtime.empty()     ? game.target_runtime
                                : game.engine_hint == "rpgmaker2k" ? "easyrpg"
                                                                  : "";
    const Upload *upload = pick_upload(uploads, runtime, error, !paid || !game.itch_key_id.empty());
    if (!upload)
        return false;
    if (upload->size == 0)
    {
        error = "itch.io nennt keine Dateigröße; ohne sie prüft Akeno den Download nicht";
        return false;
    }
    game.upload_id = std::to_string(upload->id);
    game.asset_name = upload->filename;
    game.size = upload->size;
    game.format = !upload->zip()                                                  ? "exe" // --- Windows runtime
                  : tar::format_of(upload->filename) == tar::Format::TarGz ? "tar.gz"
                  : tar::format_of(upload->filename) == tar::Format::Tar   ? "tar"
                                                                            : "zip";
    if (!upload->version.empty())
        game.version = upload->version;
    // The API answers with a redirect to a short-lived signed address on itch's storage; the
    // key never leaves api.itch.io, the download itself needs none.
    const net::Response link =
        context.http->once("https://api.itch.io/uploads/" + game.upload_id + "/download" + credentials, auth, 64 * 1024);
    std::string location = link.header("location");
    if (location.empty() && link.status == 200)
        location = json::Document::parse(link.body).root().str("url");
    if (!link.error.empty() || !is_https_url(location))
    {
        error = !link.error.empty() ? link.error
                                    : "itch.io gab keine Download-Adresse heraus (HTTP " + std::to_string(link.status) + ")";
        return false;
    }
    game.artifact_url = location;
    game.sha256.clear(); // itch.io publishes none; the size is checked and the files are only interpreted
    game.resolved = true;
    return true;
}

// ---------------------------------------------------------------------------------------
// The catalog walk

bool adult_facet(std::string_view path)
{
    static const char *words[] = {"adult", "nsfw", "erotic", "hentai", "porn", "sexual", "nudity", "lewd", "18"};
    for (const char *word : words)
        if (contains_folded(path, word))
            return true;
    return false;
}

std::vector<std::string> parse_browse_sitemap(std::string_view xml, bool allow_adult)
{
    std::vector<std::string> out;
    std::set<std::string> seen;
    const std::string_view prefix = "<loc>https://itch.io/";
    std::size_t at = 0;
    while ((at = xml.find(prefix, at)) != std::string_view::npos && out.size() < 5000)
    {
        at += prefix.size();
        const std::size_t end = xml.find("</loc>", at);
        if (end == std::string_view::npos || end - at > 120)
            break;
        const std::string path(xml.substr(at, end - at));
        // Game lists by genre or tag only; one level, plain slug characters.
        if (!starts_with(path, "games/genre-") && !starts_with(path, "games/tag-"))
            continue;
        bool plain = true;
        for (char c : path.substr(6))
            plain &= (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (!plain || (!allow_adult && adult_facet(path)))
            continue;
        if (seen.insert(path).second)
            out.push_back(path);
    }
    // Genres first (large, broad lists), tags after them.
    std::stable_partition(out.begin(), out.end(), [](const std::string &p) { return starts_with(p, "games/genre-"); });
    out.insert(out.begin(), "games");
    return out;
}

std::vector<std::string> default_shards()
{
    std::vector<std::string> out = {"games"};
    for (const Genre &genre : kGenres)
        out.push_back(std::string("games/genre-") + genre.tag);
    return out;
}

std::string shard_url(const std::string &path, int page)
{
    // "games" -> games/newest; "games/tag-x" -> games/newest/tag-x
    std::string url = "https://itch.io/games/newest" + (path.size() > 5 ? path.substr(5) : std::string()) + ".xml";
    if (page > 0)
        url += "?page=" + std::to_string(page + 1);
    return url;
}

void CatalogWalk::set_shards(std::vector<std::string> shards)
{
    shards_ = std::move(shards);
    map_.clear();
    ends_after_.clear();
    first_page_.clear();
}

bool CatalogWalk::locate(int page, int &shard, int &local)
{
    if (page < 0 || shards_.empty())
        return false;
    const auto p = static_cast<std::size_t>(page);
    if (p < map_.size())
    {
        shard = map_[p].first;
        local = map_[p].second;
        return shard < shard_count();
    }
    if (p != map_.size())
        return false; // the walk is sequential: the page before must be mapped first
    std::pair<int, int> next{0, 0};
    if (p > 0)
        next = ends_after_[p - 1] ? std::pair<int, int>{map_[p - 1].first + 1, 0}
                                  : std::pair<int, int>{map_[p - 1].first, map_[p - 1].second + 1};
    map_.push_back(next);
    ends_after_.push_back(false);
    shard = next.first;
    local = next.second;
    return shard < shard_count();
}

bool CatalogWalk::advance(int page)
{
    const auto p = static_cast<std::size_t>(page);
    if (page < 0 || p >= map_.size())
        return false;
    map_[p] = {map_[p].first + 1, 0};
    // Later pages were mapped from the old position; they are mapped again.
    map_.resize(p + 1);
    ends_after_.resize(p + 1);
    ends_after_[p] = false;
    return map_[p].first < shard_count();
}

void CatalogWalk::ended_after(int page)
{
    const auto p = static_cast<std::size_t>(page);
    if (page >= 0 && p < ends_after_.size() && !ends_after_[p])
    {
        ends_after_[p] = true;
        map_.resize(p + 1);
        ends_after_.resize(p + 1);
    }
}

void CatalogWalk::dedupe(int page, std::vector<Entry> &entries)
{
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const Entry &e) {
                                     const auto [it, inserted] = first_page_.emplace(fnv1a(e.game.id), page);
                                     return !inserted && it->second != page;
                                 }),
                  entries.end());
}

// ---------------------------------------------------------------------------------------
// Paging

PagedList::PagedList(std::size_t page_size, std::size_t window)
    : page_size_(page_size), window_(std::max<std::size_t>(2, window))
{
}

void PagedList::clear()
{
    pages_.clear();
    end_ = -1;
    error_.clear();
}

// Entries a page occupies in the grid: exact once loaded, a full page of placeholders before.
std::size_t PagedList::slot_size(const Slot &slot) const
{
    if (slot.state == Slot::State::Loaded || slot.state == Slot::State::Evicted || slot.state == Slot::State::Failed)
        return slot.size;
    return slot.size ? slot.size : page_size_;
}

std::size_t PagedList::start_of(int page) const
{
    std::size_t start = 0;
    for (int p = 0; p < page && p < static_cast<int>(pages_.size()); ++p)
        start += slot_size(pages_[static_cast<std::size_t>(p)]);
    if (page > static_cast<int>(pages_.size()))
        start += (static_cast<std::size_t>(page) - pages_.size()) * page_size_;
    return start;
}

std::size_t PagedList::count() const
{
    std::size_t total = 0;
    for (const Slot &slot : pages_)
        total += slot_size(slot);
    if (end_ < 0 && (pages_.empty() || pages_.back().state == Slot::State::Loaded ||
                     pages_.back().state == Slot::State::Evicted))
        total += page_size_; // placeholders for the page that may follow
    return total;
}

int PagedList::page_of(std::size_t index) const
{
    std::size_t start = 0;
    for (std::size_t i = 0; i < pages_.size(); ++i)
    {
        const std::size_t size = slot_size(pages_[i]);
        if (index < start + size)
            return static_cast<int>(i);
        start += size;
    }
    if (end_ >= 0 || (!pages_.empty() && pages_.back().state == Slot::State::Failed))
        return -1;
    return static_cast<int>(pages_.size() + (index - start) / page_size_);
}

const Entry *PagedList::at(std::size_t index) const
{
    std::size_t start = 0;
    for (const Slot &slot : pages_)
    {
        const std::size_t size = slot_size(slot);
        if (index < start + size)
            return slot.state == Slot::State::Loaded && index - start < slot.entries.size() ? &slot.entries[index - start]
                                                                                             : nullptr;
        start += size;
    }
    return nullptr;
}

bool PagedList::needs(int page) const
{
    if (page < 0 || (end_ >= 0 && page > end_))
        return false;
    if (page >= static_cast<int>(pages_.size()))
        return true;
    const Slot::State s = pages_[static_cast<std::size_t>(page)].state;
    return s == Slot::State::Unknown || s == Slot::State::Evicted;
}

int PagedList::wanted(std::size_t index, std::size_t ahead) const
{
    // Pages load in order: a page further down waits for the ones before it.
    for (std::size_t p = 0; p < pages_.size(); ++p)
        if (pages_[p].state == Slot::State::Unknown)
            return static_cast<int>(p);
        else if (pages_[p].state == Slot::State::Failed || pages_[p].state == Slot::State::Loading)
            break;
    const int page = page_of(index);
    if (page < 0)
        return -1;
    if (page > static_cast<int>(pages_.size()))
        return needs(static_cast<int>(pages_.size())) ? static_cast<int>(pages_.size()) : -1;
    if (needs(page))
        return page;
    if (page < static_cast<int>(pages_.size()) && pages_[static_cast<std::size_t>(page)].state != Slot::State::Loaded)
        return -1; // loading or failed
    // Close to the end of the focused page: the next one; close to its start: the previous one.
    const std::size_t start = start_of(page);
    const std::size_t size = slot_size(pages_[static_cast<std::size_t>(page)]);
    if (index + ahead >= start + size && needs(page + 1))
        return page + 1;
    if (page > 0 && index < start + ahead && needs(page - 1))
        return page - 1;
    return -1;
}

void PagedList::loading(int page)
{
    if (page < 0)
        return;
    if (static_cast<std::size_t>(page) >= pages_.size())
        pages_.resize(static_cast<std::size_t>(page) + 1);
    pages_[static_cast<std::size_t>(page)].state = Slot::State::Loading;
}

bool PagedList::is_loading(int page) const
{
    return page >= 0 && static_cast<std::size_t>(page) < pages_.size() &&
           pages_[static_cast<std::size_t>(page)].state == Slot::State::Loading;
}

bool PagedList::any_loading() const
{
    for (const Slot &slot : pages_)
        if (slot.state == Slot::State::Loading)
            return true;
    return false;
}

void PagedList::put(int page, std::vector<Entry> entries, std::size_t items)
{
    if (page < 0)
        return;
    if (static_cast<std::size_t>(page) >= pages_.size())
        pages_.resize(static_cast<std::size_t>(page) + 1);
    // Feeds shift while new games arrive: drop what a neighbouring page already shows.
    std::set<std::string> near;
    for (int p : {page - 1, page + 1})
        if (p >= 0 && static_cast<std::size_t>(p) < pages_.size())
            for (const Entry &e : pages_[static_cast<std::size_t>(p)].entries)
                near.insert(e.game.id);
    std::vector<Entry> kept;
    kept.reserve(entries.size());
    std::set<std::string> here;
    for (Entry &e : entries)
        if (!near.count(e.game.id) && here.insert(e.game.id).second)
            kept.push_back(std::move(e));
    Slot &slot = pages_[static_cast<std::size_t>(page)];
    slot.entries = std::move(kept);
    slot.size = slot.entries.size();
    slot.state = Slot::State::Loaded;
    error_.clear();
    if (items < page_size_)
    {
        end_ = page;
        pages_.resize(static_cast<std::size_t>(page) + 1);
    }
}

void PagedList::fail(int page, const std::string &error)
{
    if (page < 0)
        return;
    if (static_cast<std::size_t>(page) >= pages_.size())
        pages_.resize(static_cast<std::size_t>(page) + 1);
    pages_[static_cast<std::size_t>(page)].state = Slot::State::Failed; // keeps its last known size
    error_ = error;
}

void PagedList::reset(int page)
{
    if (page >= 0 && static_cast<std::size_t>(page) < pages_.size())
        pages_[static_cast<std::size_t>(page)].state =
            pages_[static_cast<std::size_t>(page)].size ? Slot::State::Evicted : Slot::State::Unknown;
}

void PagedList::evict(std::size_t focus)
{
    int center = page_of(focus);
    if (center < 0)
        center = std::max(0, static_cast<int>(pages_.size()) - 1);
    // The window: a third before the focus, the rest after it, shifted back at the list's end.
    const int window = static_cast<int>(window_);
    const int last = static_cast<int>(pages_.size()) - 1;
    int low = std::max(0, center - window / 3);
    if (low + window - 1 > last)
        low = std::max(0, last - window + 1);
    const int high = low + window - 1;
    for (int p = 0; p <= last; ++p)
    {
        Slot &slot = pages_[static_cast<std::size_t>(p)];
        if (p >= low && p <= high)
            continue;
        if (slot.state == Slot::State::Loaded)
        {
            slot.entries.clear();
            slot.entries.shrink_to_fit();
            slot.state = Slot::State::Evicted;
        }
        else if (slot.state == Slot::State::Failed)
            slot.state = slot.size ? Slot::State::Evicted : Slot::State::Unknown; // tried again later
    }
}

std::size_t PagedList::resident() const
{
    std::size_t n = 0;
    for (const Slot &slot : pages_)
        n += slot.state == Slot::State::Loaded;
    return n;
}

std::size_t PagedList::resident_entries() const
{
    std::size_t n = 0;
    for (const Slot &slot : pages_)
        n += slot.entries.size();
    return n;
}

// ---------------------------------------------------------------------------------------
// Rate gate

std::uint64_t RateGate::wait(std::uint64_t now) const
{
    std::uint64_t ready = std::max(last_ ? last_ + spacing_ : 0, until_);
    return ready > now ? ready - now : 0;
}

void RateGate::answered(int status, std::uint64_t now, std::string_view retry_after)
{
    if (status != 429 && status != 503)
    {
        strikes_ = 0;
        backoff_ = 0;
        return;
    }
    ++strikes_;
    std::uint64_t seconds = 0;
    if (!retry_after.empty() && std::isdigit(static_cast<unsigned char>(retry_after[0])))
        seconds = std::strtoull(std::string(retry_after).c_str(), nullptr, 10);
    std::uint64_t ms = seconds ? seconds * 1000 : std::max<std::uint64_t>(8000, backoff_ * 2);
    ms = std::min<std::uint64_t>(ms, 300000);
    backoff_ = ms;
    until_ = now + ms;
}

// ---------------------------------------------------------------------------------------
// Disk cache

namespace
{
// The first bytes of a file (read_file refuses files above its limit).
std::string read_head(const std::string &path, std::size_t count)
{
    std::string data(count, '\0');
    const int file = ::open(path.c_str(), O_RDONLY);
    if (file < 0)
        return {};
    const ssize_t got = ::read(file, data.data(), count);
    ::close(file);
    data.resize(got > 0 ? static_cast<std::size_t>(got) : 0);
    return data;
}
} // namespace

std::string DiskCache::path(const std::string &key) const { return fs::join(dir_, hex64(fnv1a(key)) + ".cache"); }

std::optional<std::string> DiskCache::get(const std::string &key, std::int64_t now, std::int64_t max_age,
                                          bool *stale) const
{
    const auto text = fs::read_file(path(key), 16 * 1024 * 1024);
    if (!text)
        return std::nullopt;
    // "AKENO-ITCH-CACHE 1 <time>\n<key>\n<body>"
    const std::size_t line = text->find('\n');
    if (line == std::string::npos || !starts_with(*text, "AKENO-ITCH-CACHE 1 "))
        return std::nullopt;
    const std::int64_t stored = std::strtoll(text->c_str() + 19, nullptr, 10);
    const std::size_t key_end = text->find('\n', line + 1);
    if (key_end == std::string::npos || text->compare(line + 1, key_end - line - 1, key) != 0)
        return std::nullopt; // another key with the same hash
    const bool expired = now - stored >= max_age || stored > now + 3600;
    if (expired && !stale)
        return std::nullopt;
    if (stale)
        *stale = expired;
    return text->substr(key_end + 1);
}

bool DiskCache::put(const std::string &key, std::string_view body, std::int64_t now) const
{
    if (!fs::is_dir(dir_) && !fs::make_dirs(dir_))
        return false;
    std::string text = "AKENO-ITCH-CACHE 1 " + std::to_string(now) + "\n" + key + "\n";
    text.append(body);
    return fs::write_atomic(path(key), text);
}

void DiskCache::remove(const std::string &key) const { fs::remove_tree(path(key)); }

std::size_t DiskCache::prune(std::int64_t now, std::int64_t max_age, std::size_t max_files) const
{
    struct Item
    {
        std::string path;
        std::int64_t stored;
    };
    std::vector<Item> items;
    std::size_t removed = 0;
    for (const fs::Entry &entry : fs::list(dir_))
    {
        if (entry.directory || !ends_with(entry.name, ".cache"))
            continue;
        const std::string file = fs::join(dir_, entry.name);
        const std::string head = read_head(file, 64);
        const std::int64_t stored =
            starts_with(head, "AKENO-ITCH-CACHE 1 ") ? std::strtoll(head.c_str() + 19, nullptr, 10) : 0;
        if (now - stored >= max_age)
        {
            removed += fs::remove_tree(file);
            continue;
        }
        items.push_back({file, stored});
    }
    if (items.size() > max_files)
    {
        std::sort(items.begin(), items.end(), [](const Item &a, const Item &b) { return a.stored < b.stored; });
        for (std::size_t i = 0; i < items.size() - max_files; ++i)
            removed += fs::remove_tree(items[i].path);
    }
    return removed;
}

} // namespace akeno::itch
