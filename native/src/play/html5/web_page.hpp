// Akeno Gaming Hub - HTML5 runtime: one web game page (QuickJS + a browser environment + Canvas 2D).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// No browser: the entry HTML is read for its <script>, <canvas>, <img>, <style> and <body>
// parts; scripts run in QuickJS (an interpreter, no JIT) with the DOM, timers, XHR/fetch of
// the game folder, localStorage, Web Audio/HTMLAudioElement and the Gamepad API defined in
// prelude.js.inc. The host (html5_backend.cpp) calls frame() once per display refresh, feeds
// input and shows display(). Nothing here touches SDL, so the tests run it headless.
#pragma once

#include "play/html5/canvas2d.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct JSRuntime;
struct JSContext;

namespace akeno::html5
{

// Sound for the page; html5_backend.cpp implements it on SDL audio. Ids < 0 mean "none".
class AudioHost
{
  public:
    virtual ~AudioHost() = default;
    virtual int load(const std::string &path) = 0;                     // file of the game folder
    virtual int decode(const std::uint8_t *data, std::size_t size) = 0; // decodeAudioData
    virtual double duration(int clip) = 0;
    virtual int play(int clip, bool loop, float volume, double offset) = 0; // -> voice
    virtual void stop(int voice) = 0;
    virtual void volume(int voice, float volume) = 0;
    virtual bool playing(int voice) = 0;
    virtual double time(int voice) = 0;
};

struct PageOptions
{
    std::string root;        // the game folder (absolute)
    std::string entry;       // entry page relative to root ("index.html", "www/index.html")
    std::string data_dir;    // <saves>/webdata: localStorage.json
    std::string font;        // TrueType file for fillText (the hub's Inter)
    int view_width = 1920, view_height = 1080; // window.innerWidth/innerHeight
    AudioHost *audio = nullptr;
};

class WebPage
{
  public:
    WebPage();
    ~WebPage();
    WebPage(const WebPage &) = delete;
    WebPage &operator=(const WebPage &) = delete;

    // Reads the entry page and runs its scripts. False with `error` (German) when the page
    // cannot be read or QuickJS cannot start; script errors are logged, not fatal (as in a browser).
    bool open(const PageOptions &options, std::string &error);
    // Timers due at `now_ms`, then requestAnimationFrame callbacks, then promise jobs.
    void frame(double now_ms);
    // DOM KeyboardEvent.code ("ArrowLeft", "KeyZ", "Enter"). from_pad: synthesised from the
    // controller, dropped once the game reads navigator.getGamepads() itself.
    void key(bool down, const std::string &code, bool from_pad = false);
    // "mousedown", "mouseup", "mousemove", "wheel" in display-canvas pixels.
    void mouse(const char *type, double x, double y, int button);
    // Standard-mapping gamepad: 17 buttons, 4 axes.
    void pad(int index, bool connected, const float *buttons, const float *axes);
    // Runs before leaving: beforeunload/unload, localStorage written.
    void close();

    const Surface *display() const; // the canvas the player sees, or nullptr
    Color page_background{1, 1, 1, 1}, canvas_background{0, 0, 0, 0};
    bool exit_requested() const { return exit_; }
    bool reload_requested() const { return reload_; }
    const std::vector<std::string> &errors() const { return errors_; }
    std::uint64_t frames() const { return frames_; }

    // used by the native bindings
    struct Native;
    double now() const { return now_; }
    void log(int level, const std::string &text);
    bool run_script_file(const std::string &relative);
    bool eval(const std::string &code, const std::string &name, bool module = false);
    std::optional<std::string> read(const std::string &relative) const;
    int add_surface(std::shared_ptr<Surface> s);
    std::shared_ptr<Surface> surface(int id) const;
    void free_surface(int id);
    const Font *font() const { return &font_; }
    void Native_set_display(int id) { display_ = id; }
    int Native_display() const { return display_; }
    const std::string &Native_data_dir() const { return options_.data_dir; }
    void Native_request(bool exit, bool reload) { exit_ = exit_ || exit; reload_ = reload_ || reload; }
    AudioHost *Native_audio() const { return options_.audio; }

  private:
    friend struct Native;
    void drain_jobs();
    void parse_html(const std::string &html);

    PageOptions options_;
    JSRuntime *rt_ = nullptr;
    JSContext *ctx_ = nullptr;
    std::vector<std::shared_ptr<Surface>> surfaces_;
    std::vector<int> free_ids_;
    int display_ = -1;
    Font font_;
    double now_ = 0;
    bool exit_ = false, reload_ = false;
    std::vector<std::string> errors_;
    std::uint64_t frames_ = 0;
    std::string base_dir_;
};

// The entry page's parts, in document order (exposed for the tests).
struct HtmlNode
{
    std::string tag;                         // lower case; "#text" never appears
    std::map<std::string, std::string> attrs; // lower-case names
    std::string text;                        // <script>/<style>/<title> contents
};
std::vector<HtmlNode> parse_html_nodes(const std::string &html);

} // namespace akeno::html5
