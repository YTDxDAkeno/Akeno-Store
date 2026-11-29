// Akeno Gaming Hub - HTML5 runtime page tests: Canvas 2D rasteriser, HTML parsing, the browser
// environment in QuickJS, and the real MDN Breakout game (CC0) played headless for some frames.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/fs.hpp"
#include "play/html5/audio_mixer.hpp"
#include "play/html5/canvas2d.hpp"
#include "play/html5/web_page.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace akeno;
using namespace akeno::html5;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        ++g_checks;                                                                                                    \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            ++g_failures;                                                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                       \
        }                                                                                                              \
    } while (0)

static const char *kBase = "/tmp/akeno-html5-page-tests";

struct Px
{
    int r, g, b, a;
};
static Px at(const Surface &s, int x, int y)
{
    const std::uint8_t *p = s.data() + (static_cast<std::size_t>(y) * s.width() + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}
static bool near(const Px &p, int r, int g, int b, int a, int tol = 3)
{
    return std::abs(p.r - r) <= tol && std::abs(p.g - g) <= tol && std::abs(p.b - b) <= tol && std::abs(p.a - a) <= tol;
}

static void test_colors()
{
    Color c;
    CHECK(parse_color("#0095DD", c) && std::lround(c.g * 255) == 0x95 && c.a == 1);
    CHECK(parse_color("#fff", c) && c.r == 1);
    CHECK(parse_color("rgba(255, 0, 0, 0.5)", c) && c.r == 1 && std::fabs(c.a - 0.5) < 1e-6);
    CHECK(parse_color("rgb(0 128 255 / 50%)", c) && std::fabs(c.a - 0.5) < 1e-6);
    CHECK(parse_color("hsl(120, 100%, 50%)", c) && c.g > 0.99 && c.r < 0.01);
    CHECK(parse_color("CornflowerBlue", c) && std::lround(c.b * 255) == 0xed);
    CHECK(parse_color("transparent", c) && c.a == 0);
    CHECK(!parse_color("nonsense", c) && !parse_color("#12345", c));
    CHECK(color_string({1, 0, 0, 1}) == "#ff0000");
}

static void test_canvas()
{
    auto s = std::make_shared<Surface>(100, 100);
    Context2D ctx(s);
    ctx.state().fill.color = {1, 0, 0, 1};
    ctx.fill_rect(10, 10, 20, 20);
    CHECK(near(at(*s, 15, 15), 255, 0, 0, 255));
    CHECK(near(at(*s, 9, 15), 0, 0, 0, 0));
    CHECK(near(at(*s, 30, 15), 0, 0, 0, 0)); // right edge exclusive
    // half-pixel edge: half coverage
    ctx.state().fill.color = {0, 0, 1, 1};
    ctx.fill_rect(50.5, 50, 10, 10);
    CHECK(near(at(*s, 50, 55), 0, 0, 128, 128, 4));
    // global alpha, premultiplied
    ctx.clear_rect(0, 0, 100, 100);
    ctx.state().alpha = 0.5;
    ctx.state().fill.color = {0, 1, 0, 1};
    ctx.fill_rect(0, 0, 10, 10);
    CHECK(near(at(*s, 5, 5), 0, 128, 0, 128, 2));
    ctx.state().alpha = 1;
    // arc fills a disc
    ctx.clear_rect(0, 0, 100, 100);
    ctx.begin_path();
    ctx.arc(50, 50, 20, 0, 2 * M_PI, false);
    ctx.state().fill.color = {1, 1, 1, 1};
    ctx.fill();
    CHECK(near(at(*s, 50, 50), 255, 255, 255, 255));
    CHECK(near(at(*s, 50, 32), 255, 255, 255, 255));
    CHECK(near(at(*s, 50, 25), 0, 0, 0, 0));
    CHECK(near(at(*s, 65, 65), 0, 0, 0, 0)); // outside the circle (diagonal distance 21.2)
    // transform: translate + rotate 90 degrees
    ctx.clear_rect(0, 0, 100, 100);
    ctx.save();
    ctx.translate(50, 50);
    ctx.rotate(M_PI / 2);
    ctx.state().fill.color = {1, 0, 0, 1};
    ctx.fill_rect(0, 0, 30, 5); // becomes x 45..50, y 50..80
    ctx.restore();
    CHECK(near(at(*s, 47, 70), 255, 0, 0, 255));
    CHECK(near(at(*s, 70, 52), 0, 0, 0, 0));
    // stroke
    ctx.clear_rect(0, 0, 100, 100);
    ctx.begin_path();
    ctx.move_to(10, 10);
    ctx.line_to(90, 10);
    ctx.state().line_width = 4;
    ctx.state().stroke.color = {0, 0, 1, 1};
    ctx.stroke();
    CHECK(near(at(*s, 50, 10), 0, 0, 255, 255));
    CHECK(near(at(*s, 50, 13), 0, 0, 0, 0));
    // evenodd: a hole
    ctx.clear_rect(0, 0, 100, 100);
    ctx.begin_path();
    ctx.rect(10, 10, 80, 80);
    ctx.rect(30, 30, 40, 40);
    ctx.state().fill.color = {1, 1, 1, 1};
    ctx.fill(true);
    CHECK(near(at(*s, 20, 20), 255, 255, 255, 255) && near(at(*s, 50, 50), 0, 0, 0, 0));
    // drawImage: scaled, nearest
    auto img = std::make_shared<Surface>(2, 2);
    Context2D ictx(img);
    ictx.state().fill.color = {1, 0, 0, 1};
    ictx.fill_rect(0, 0, 1, 2);
    ictx.state().fill.color = {0, 1, 0, 1};
    ictx.fill_rect(1, 0, 1, 2);
    ctx.clear_rect(0, 0, 100, 100);
    ctx.state().smoothing = false;
    ctx.draw_image(*img, 0, 0, 2, 2, 0, 0, 40, 40);
    CHECK(near(at(*s, 10, 10), 255, 0, 0, 255) && near(at(*s, 30, 10), 0, 255, 0, 255));
    CHECK(near(at(*s, 45, 10), 0, 0, 0, 0));
    // source rectangle: just the green half
    ctx.clear_rect(0, 0, 100, 100);
    ctx.draw_image(*img, 1, 0, 1, 2, 0, 0, 10, 10);
    CHECK(near(at(*s, 2, 2), 0, 255, 0, 255));
    // clip
    ctx.clear_rect(0, 0, 100, 100);
    ctx.save();
    ctx.begin_path();
    ctx.rect(0, 0, 50, 100);
    ctx.clip();
    ctx.state().fill.color = {1, 1, 1, 1};
    ctx.fill_rect(0, 0, 100, 100);
    ctx.restore();
    CHECK(near(at(*s, 25, 50), 255, 255, 255, 255) && near(at(*s, 75, 50), 0, 0, 0, 0));
    // linear gradient left -> right, black to white
    ctx.clear_rect(0, 0, 100, 100);
    auto g = std::make_shared<Gradient>();
    g->x0 = 0, g->x1 = 100;
    g->stops = {{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}};
    ctx.state().fill = Style{};
    ctx.state().fill.gradient = g;
    ctx.fill_rect(0, 0, 100, 100);
    CHECK(at(*s, 5, 5).r < 30 && at(*s, 95, 5).r > 225 && std::abs(at(*s, 50, 5).r - 128) < 6);
    // image data round trip (straight alpha)
    const std::uint8_t rgba[4] = {200, 100, 50, 128};
    ctx.put_image_data(rgba, 1, 1, 3, 3);
    const auto back = ctx.get_image_data(3, 3, 1, 1);
    CHECK(std::abs(back[0] - 200) <= 2 && std::abs(back[1] - 100) <= 2 && back[3] == 128);
}

static void test_html()
{
    const auto nodes = parse_html_nodes(
        "<!DOCTYPE html><html><head><style>canvas{background:#eee}</style><script src=\"a.js\"></script></head>"
        "<!-- <script>no</script> --><body onload='go()'><canvas id=c width=480 height=\"320\"></canvas>"
        "<script>if (1 < 2) x = '</div>';</script></body></html>");
    std::vector<std::string> tags;
    for (const auto &n : nodes)
        tags.push_back(n.tag);
    CHECK(nodes.size() == 7);
    CHECK(nodes.size() > 6 && nodes[1].tag == "head" && nodes[2].tag == "style" && nodes[2].text == "canvas{background:#eee}");
    CHECK(nodes.size() > 6 && nodes[3].attrs.at("src") == "a.js");
    CHECK(nodes.size() > 6 && nodes[4].tag == "body" && nodes[4].attrs.at("onload") == "go()");
    CHECK(nodes.size() > 6 && nodes[5].attrs.at("width") == "480" && nodes[5].attrs.at("id") == "c");
    CHECK(nodes.size() > 6 && nodes[6].text == "if (1 < 2) x = '</div>';");
}

static std::string font_path() { return std::string(AKENO_ASSET_DIR) + "/fonts/Inter-Regular.ttf"; }

// A page that exercises the environment and reports through the canvas and localStorage.
static void test_environment()
{
    const std::string root = std::string(kBase) + "/env";
    fs::remove_tree(root);
    fs::make_dirs(root + "/data");
    fs::write_atomic(root + "/data/level.json", R"({"name":"Eins","w":3})");
    fs::write_atomic(root + "/game.js", R"JS(
var results = {};
var cv = document.getElementById('screen');
var ctx = cv.getContext('2d');
results.size = cv.width + 'x' + cv.height;
results.ctx = typeof ctx.fillRect;
results.sameCtx = cv.getContext('2d') === ctx;
var xhr = new XMLHttpRequest();
xhr.open('GET', 'data/level.json');
xhr.onload = function () { results.xhr = xhr.status + ':' + JSON.parse(xhr.responseText).name; };
xhr.send();
fetch('data/level.json').then(function (r) { return r.json(); }).then(function (j) { results.fetch = j.w; });
fetch('https://example.com/x').catch(function () { results.offline = true; });
fetch('missing.json').then(function (r) { results.missing = r.status; });
var t0 = 0;
setTimeout(function () { results.timeout = performance.now(); }, 50);
var n = 0; var iv = setInterval(function () { if (++n == 3) clearInterval(iv); }, 10);
var frames = 0;
function loop(t) { frames++; ctx.fillStyle = '#ff0000'; ctx.fillRect(0, 0, 10, 10); requestAnimationFrame(loop); }
requestAnimationFrame(loop);
document.addEventListener('keydown', function (e) { results.key = e.code + '/' + e.keyCode + '/' + e.key; });
window.addEventListener('load', function () { results.loaded = document.readyState; });
results.count = (parseInt(localStorage.getItem('count') || '0') + 1);
localStorage.setItem('count', String(results.count));
localStorage.best = 'x';
var grad = ctx.createLinearGradient(0, 0, 10, 0); grad.addColorStop(0, 'red'); grad.addColorStop(1, 'blue');
ctx.fillStyle = grad; results.grad = typeof ctx.fillStyle;
ctx.fillStyle = 'rgba(0, 255, 0, 0.5)'; results.style = ctx.fillStyle;
ctx.font = 'bold 20px Arial'; results.text = ctx.measureText('Hallo').width > 30;
var id = ctx.getImageData(0, 0, 2, 2); results.imgdata = id.data.length + ':' + (id instanceof ImageData);
results.ua = navigator.userAgent.indexOf('Akeno') >= 0;
results.pads = navigator.getGamepads().length;
results.te = new TextDecoder().decode(new TextEncoder().encode('äö'));
results.b64 = atob(btoa('hi'));
results.audio = typeof new Audio().play;
results.ws = typeof WebSocket;
window.addEventListener('gamepadconnected', function (e) { results.pad = e.gamepad.mapping + ':' + e.gamepad.buttons.length; });
)JS");
    fs::write_atomic(root + "/index.html",
                     "<html><head><title>Test</title><style>body{background-color:#102030}</style></head><body>"
                     "<canvas id=\"screen\" width=\"64\" height=\"48\"></canvas><script src=\"game.js\"></script>"
                     "<script>results.inline = typeof cv;</script></body></html>");
    for (int run = 1; run <= 2; ++run)
    {
        WebPage page;
        PageOptions o;
        o.root = root;
        o.entry = "index.html";
        o.data_dir = root + "/saves/webdata";
        o.font = font_path();
        std::string error;
        CHECK(page.open(o, error));
        if (!error.empty())
            std::fprintf(stderr, "%s\n", error.c_str());
        for (int i = 0; i < 10; ++i)
            page.frame(i * 16.7);
        page.key(true, "ArrowLeft");
        const float buttons[17] = {1};
        const float axes[4] = {0};
        page.pad(0, true, buttons, axes);
        page.frame(200);
        CHECK(page.eval("if (results.size !== '64x48' || results.ctx !== 'function' || !results.sameCtx) throw new Error('canvas ' + JSON.stringify(results));", "check"));
        CHECK(page.eval("if (results.xhr !== '200:Eins' || results.fetch !== 3 || results.offline !== true || results.missing !== 404) throw new Error('files ' + JSON.stringify(results));", "check"));
        CHECK(page.eval("if (!(results.timeout >= 50) || n !== 3 || frames < 9) throw new Error('timers ' + JSON.stringify(results) + n + ' ' + frames);", "check"));
        CHECK(page.eval("if (results.key !== 'ArrowLeft/37/ArrowLeft' || results.loaded !== 'complete' || results.inline !== 'object') throw new Error('events ' + JSON.stringify(results));", "check"));
        CHECK(page.eval("if (results.count !== " + std::to_string(run) + ") throw new Error('storage ' + results.count);", "check"));
        CHECK(page.eval("if (results.grad !== 'object' || results.style !== 'rgba(0, 255, 0, 0.5)' || !results.text || results.imgdata !== '16:true') throw new Error('ctx ' + JSON.stringify(results));", "check"));
        CHECK(page.eval("if (!results.ua || results.pads !== 4 || results.te !== 'äö' || results.b64 !== 'hi' || results.audio !== 'function' || results.ws !== 'function') throw new Error('env ' + JSON.stringify(results));", "check"));
        CHECK(page.eval("if (results.pad !== 'standard:17' || navigator.getGamepads()[0].buttons[0].pressed !== true) throw new Error('pad ' + JSON.stringify(results));", "check"));
        CHECK(page.display() && page.display()->width() == 64);
        CHECK(page.display() && near(at(*page.display(), 5, 5), 255, 0, 0, 255));
        CHECK(std::lround(page.page_background.b * 255) == 0x30);
        page.close();
        CHECK(page.errors().empty());
        for (const auto &e : page.errors())
            std::fprintf(stderr, "  page error: %s\n", e.c_str());
    }
    const auto saved = fs::read_file(root + "/saves/webdata/localStorage.json");
    CHECK(saved && saved->find("\"count\":\"2\"") != std::string::npos && saved->find("\"best\":\"x\"") != std::string::npos);
}

// The real game: MDN Breakout (CC0), unchanged, from tests/fixtures/html5/breakout.
static void test_breakout()
{
    WebPage page;
    PageOptions o;
    o.root = std::string(AKENO_FIXTURES) + "/html5/breakout";
    o.entry = "index.html";
    o.data_dir = std::string(kBase) + "/breakout-saves";
    o.font = font_path();
    o.view_width = 1280;
    o.view_height = 720;
    std::string error;
    CHECK(page.open(o, error));
    page.frame(0);
    const Surface *s = page.display();
    CHECK(s && s->width() == 480 && s->height() == 320);
    if (!s)
        return;
    // first brick row: x 30..105, y 30..50, colour #0095DD
    CHECK(near(at(*s, 60, 40), 0x00, 0x95, 0xDD, 255));
    CHECK(near(at(*s, 110, 40), 0, 0, 0, 0)); // padding between bricks
    // paddle at the bottom centre: x 202.5..277.5, y 310..320
    CHECK(near(at(*s, 240, 315), 0x00, 0x95, 0xDD, 255));
    // score text drawn at the top left
    int text = 0;
    for (int y = 5; y < 25; ++y)
        for (int x = 8; x < 70; ++x)
            text += at(*s, x, y).a > 128;
    CHECK(text > 40);
    CHECK(std::lround(page.canvas_background.r * 255) == 0xee);
    // the ball (start 240,290, moving +2,-2 per frame): after 30 frames at 300,230 (+-1)
    for (int i = 1; i <= 30; ++i)
        page.frame(i * 16.7);
    CHECK(near(at(*s, 302, 230), 0x00, 0x95, 0xDD, 255));
    CHECK(near(at(*s, 240, 290), 0, 0, 0, 0));
    // the controller's d-pad arrives as ArrowRight: the paddle moves 7 px per frame
    page.key(true, "ArrowRight", true);
    for (int i = 31; i <= 50; ++i)
        page.frame(i * 16.7);
    page.key(false, "ArrowRight", true);
    CHECK(near(at(*s, 210, 315), 0, 0, 0, 0)); // the left part of the old paddle position is empty
    CHECK(near(at(*s, 400, 315), 0x00, 0x95, 0xDD, 255));
    CHECK(page.errors().empty());
    for (const auto &e : page.errors())
        std::fprintf(stderr, "  page error: %s\n", e.c_str());
    // play on until the ball falls and the game logs no errors (it reloads on game over)
    for (int i = 51; i <= 1500 && !page.reload_requested(); ++i)
        page.frame(i * 16.7);
    CHECK(page.errors().empty());
    std::printf("html5 page: breakout ran %llu frames%s\n", static_cast<unsigned long long>(page.frames()),
                page.reload_requested() ? " (game over -> reload)" : "");
}

static void test_audio()
{
    // 0.1 s of 22050 Hz mono 16-bit: resampled to 48 kHz stereo
    std::string wav = "RIFF____WAVEfmt ";
    auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) wav += static_cast<char>((v >> (8 * i)) & 255); };
    auto u16 = [&](std::uint16_t v) { wav += static_cast<char>(v & 255); wav += static_cast<char>(v >> 8); };
    u32(16); u16(1); u16(1); u32(22050); u32(44100); u16(2); u16(16);
    wav += "data"; u32(2205 * 2);
    for (int i = 0; i < 2205; ++i)
        u16(static_cast<std::uint16_t>(16384));
    std::vector<float> out;
    CHECK(decode_wav(reinterpret_cast<const std::uint8_t *>(wav.data()), wav.size(), out));
    CHECK(out.size() / 2 >= 4790 && out.size() / 2 <= 4801 && std::fabs(out[100] - 0.5f) < 1e-3);
    CHECK(!decode_ogg(reinterpret_cast<const std::uint8_t *>(wav.data()), wav.size(), out));
    AudioMixer mixer([&](const std::string &p) -> std::optional<std::string> { if (p == "a.wav") return wav; return std::nullopt; });
    const int clip = mixer.load("a.wav");
    CHECK(clip >= 0 && mixer.load("a.wav") == clip && mixer.load("b.mp3") < 0);
    CHECK(std::fabs(mixer.duration(clip) - 0.1) < 0.002);
    const int v = mixer.play(clip, false, 0.5f, 0);
    float buf[2 * 1024];
    mixer.mix(buf, 1024);
    CHECK(mixer.playing(v) && std::fabs(buf[10] - 0.25f) < 1e-3);
    for (int i = 0; i < 5; ++i)
        mixer.mix(buf, 1024);
    CHECK(!mixer.playing(v));
    const int l = mixer.play(clip, true, 1, 0);
    for (int i = 0; i < 10; ++i)
        mixer.mix(buf, 1024);
    CHECK(mixer.playing(l));
    mixer.stop(l);
    CHECK(!mixer.playing(l) && !mixer.playing(v));
}

int main()
{
    test_audio();
    fs::remove_tree(kBase);
    fs::make_dirs(kBase);
    test_colors();
    test_canvas();
    test_html();
    test_environment();
    test_breakout();
    std::printf("html5 page: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
