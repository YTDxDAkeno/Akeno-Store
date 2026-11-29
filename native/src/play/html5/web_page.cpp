// Akeno Gaming Hub - HTML5 runtime: one web game page (see web_page.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/html5/web_page.hpp"

#include "core/fs.hpp"
#include "platform/platform.hpp"
#include "play/library.hpp"
#include "runtime/html5.hpp"

#include "quickjs.h"
#include "stb_image.h"

#include <cctype>
#include <cmath>
#include <cstring>

namespace akeno::html5
{

// ---- HTML ------------------------------------------------------------------------------------------

namespace
{

std::string lower(std::string s)
{
    for (char &c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool iequals_at(const std::string &s, std::size_t at, const char *word)
{
    for (std::size_t i = 0; word[i]; ++i)
        if (at + i >= s.size() || std::tolower(static_cast<unsigned char>(s[at + i])) != word[i])
            return false;
    return true;
}

std::string decode_attr(const std::string &v)
{
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i)
    {
        if (v[i] == '&')
        {
            static const std::pair<const char *, char> entities[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'},
                                                                    {"&quot;", '"'}, {"&#39;", '\''}, {"&apos;", '\''}};
            bool done = false;
            for (const auto &[name, c] : entities)
                if (v.compare(i, std::strlen(name), name) == 0)
                {
                    out += c;
                    i += std::strlen(name) - 1;
                    done = true;
                    break;
                }
            if (done)
                continue;
        }
        out += v[i];
    }
    return out;
}

} // namespace

std::vector<HtmlNode> parse_html_nodes(const std::string &html)
{
    std::vector<HtmlNode> out;
    std::size_t i = 0;
    while ((i = html.find('<', i)) != std::string::npos)
    {
        if (html.compare(i, 4, "<!--") == 0)
        {
            const auto end = html.find("-->", i + 4);
            if (end == std::string::npos)
                break;
            i = end + 3;
            continue;
        }
        if (i + 1 >= html.size() || !std::isalpha(static_cast<unsigned char>(html[i + 1])))
        {
            ++i;
            continue;
        }
        std::size_t p = i + 1;
        while (p < html.size() && (std::isalnum(static_cast<unsigned char>(html[p])) || html[p] == '-'))
            ++p;
        HtmlNode node;
        node.tag = lower(html.substr(i + 1, p - i - 1));
        // attributes
        while (p < html.size() && html[p] != '>')
        {
            while (p < html.size() && (std::isspace(static_cast<unsigned char>(html[p])) || html[p] == '/'))
                ++p;
            if (p >= html.size() || html[p] == '>')
                break;
            std::size_t n = p;
            while (n < html.size() && !std::isspace(static_cast<unsigned char>(html[n])) && html[n] != '=' && html[n] != '>' &&
                   html[n] != '/')
                ++n;
            std::string name = lower(html.substr(p, n - p));
            p = n;
            std::string value;
            while (p < html.size() && std::isspace(static_cast<unsigned char>(html[p])))
                ++p;
            if (p < html.size() && html[p] == '=')
            {
                ++p;
                while (p < html.size() && std::isspace(static_cast<unsigned char>(html[p])))
                    ++p;
                if (p < html.size() && (html[p] == '"' || html[p] == '\''))
                {
                    const char q = html[p];
                    const auto end = html.find(q, p + 1);
                    if (end == std::string::npos)
                        return out;
                    value = html.substr(p + 1, end - p - 1);
                    p = end + 1;
                }
                else
                {
                    std::size_t e = p;
                    while (e < html.size() && !std::isspace(static_cast<unsigned char>(html[e])) && html[e] != '>')
                        ++e;
                    value = html.substr(p, e - p);
                    p = e;
                }
            }
            if (!name.empty() && !node.attrs.count(name))
                node.attrs[name] = decode_attr(value);
            if (p == n && (p >= html.size() || html[p] != '>'))
                ++p; // never stall
        }
        i = p < html.size() ? p + 1 : p;
        if (node.tag == "script" || node.tag == "style" || node.tag == "title" || node.tag == "textarea")
        {
            // raw text up to the closing tag
            std::size_t end = i;
            const std::string close = "</" + node.tag;
            while ((end = html.find("</", end)) != std::string::npos && !iequals_at(html, end, close.c_str()))
                end += 2;
            if (end == std::string::npos)
                end = html.size();
            node.text = html.substr(i, end - i);
            const auto gt = html.find('>', end);
            i = gt == std::string::npos ? html.size() : gt + 1;
        }
        out.push_back(std::move(node));
    }
    return out;
}

// ---- native bindings ---------------------------------------------------------------------------

namespace
{

JSClassID g_ctx_class = 0, g_gradient_class = 0, g_pattern_class = 0;

struct CtxObj
{
    WebPage *page;
    int sid;
    Context2D ctx;
    CtxObj(WebPage *p, int id, std::shared_ptr<Surface> s) : page(p), sid(id), ctx(std::move(s)) {}
};

WebPage *page_of(JSContext *ctx) { return static_cast<WebPage *>(JS_GetContextOpaque(ctx)); }

std::string str(JSContext *ctx, JSValueConst v)
{
    size_t len = 0;
    const char *s = JS_ToCStringLen(ctx, &len, v);
    if (!s)
        return {};
    std::string out(s, len);
    JS_FreeCString(ctx, s);
    return out;
}

double num(JSContext *ctx, JSValueConst v, double fallback = 0)
{
    double d = fallback;
    if (JS_IsUndefined(v) || JS_ToFloat64(ctx, &d, v) != 0)
        return fallback;
    return d;
}

double arg(JSContext *ctx, int argc, JSValueConst *argv, int i, double fallback = 0)
{
    return i < argc ? num(ctx, argv[i], fallback) : fallback;
}

CtxObj *self(JSContext *ctx, JSValueConst this_val) { return static_cast<CtxObj *>(JS_GetOpaque2(ctx, this_val, g_ctx_class)); }

std::vector<std::uint8_t> base64_decode(const std::string &in)
{
    std::vector<std::uint8_t> out;
    int val = 0, bits = -8;
    for (unsigned char c : in)
    {
        int d;
        if (c >= 'A' && c <= 'Z')
            d = c - 'A';
        else if (c >= 'a' && c <= 'z')
            d = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            d = c - '0' + 52;
        else if (c == '+' || c == '-')
            d = 62;
        else if (c == '/' || c == '_')
            d = 63;
        else
            continue;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0)
        {
            out.push_back(static_cast<std::uint8_t>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

std::string base64_encode(const std::uint8_t *data, std::size_t size)
{
    static const char *chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < size; i += 3)
    {
        const unsigned v = (data[i] << 16) | (i + 1 < size ? data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        out += chars[(v >> 18) & 63];
        out += chars[(v >> 12) & 63];
        out += i + 1 < size ? chars[(v >> 6) & 63] : '=';
        out += i + 2 < size ? chars[v & 63] : '=';
    }
    return out;
}

// ---- Context2D methods --------------------------------------------------------------------------

#define CTX_METHOD(name) JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
#define CTX_SELF                                                                                                       \
    CtxObj *o = self(ctx, this_val);                                                                                   \
    if (!o)                                                                                                            \
        return JS_EXCEPTION;                                                                                           \
    (void)argc;                                                                                                        \
    (void)argv;
#define A(i) arg(ctx, argc, argv, i)

CTX_METHOD(c_save) { CTX_SELF o->ctx.save(); return JS_UNDEFINED; }
CTX_METHOD(c_restore) { CTX_SELF o->ctx.restore(); return JS_UNDEFINED; }
CTX_METHOD(c_translate) { CTX_SELF o->ctx.translate(A(0), A(1)); return JS_UNDEFINED; }
CTX_METHOD(c_scale) { CTX_SELF o->ctx.scale(A(0), arg(ctx, argc, argv, 1, A(0))); return JS_UNDEFINED; }
CTX_METHOD(c_rotate) { CTX_SELF o->ctx.rotate(A(0)); return JS_UNDEFINED; }
CTX_METHOD(c_transform) { CTX_SELF o->ctx.transform({A(0), A(1), A(2), A(3), A(4), A(5)}); return JS_UNDEFINED; }
CTX_METHOD(c_set_transform)
{
    CTX_SELF
    if (argc == 1 && JS_IsObject(argv[0]))
    {
        auto get = [&](const char *k, double d) {
            JSValue v = JS_GetPropertyStr(ctx, argv[0], k);
            const double r = num(ctx, v, d);
            JS_FreeValue(ctx, v);
            return r;
        };
        o->ctx.set_transform({get("a", 1), get("b", 0), get("c", 0), get("d", 1), get("e", 0), get("f", 0)});
    }
    else if (argc == 0)
        o->ctx.set_transform({});
    else
        o->ctx.set_transform({A(0), A(1), A(2), A(3), A(4), A(5)});
    return JS_UNDEFINED;
}
CTX_METHOD(c_reset_transform) { CTX_SELF o->ctx.set_transform({}); return JS_UNDEFINED; }
CTX_METHOD(c_get_transform)
{
    CTX_SELF
    const Matrix &m = o->ctx.matrix();
    JSValue r = JS_NewObject(ctx);
    const char *keys[] = {"a", "b", "c", "d", "e", "f"};
    const double vals[] = {m.a, m.b, m.c, m.d, m.e, m.f};
    for (int i = 0; i < 6; ++i)
        JS_SetPropertyStr(ctx, r, keys[i], JS_NewFloat64(ctx, vals[i]));
    return r;
}
CTX_METHOD(c_begin_path) { CTX_SELF o->ctx.begin_path(); return JS_UNDEFINED; }
CTX_METHOD(c_move_to) { CTX_SELF o->ctx.move_to(A(0), A(1)); return JS_UNDEFINED; }
CTX_METHOD(c_line_to) { CTX_SELF o->ctx.line_to(A(0), A(1)); return JS_UNDEFINED; }
CTX_METHOD(c_close_path) { CTX_SELF o->ctx.close_path(); return JS_UNDEFINED; }
CTX_METHOD(c_rect) { CTX_SELF o->ctx.rect(A(0), A(1), A(2), A(3)); return JS_UNDEFINED; }
CTX_METHOD(c_round_rect)
{
    CTX_SELF
    const double x = A(0), y = A(1), w = A(2), h = A(3);
    double r = 0;
    if (argc > 4)
    {
        if (JS_IsArray(argv[4]))
        {
            JSValue v = JS_GetPropertyUint32(ctx, argv[4], 0);
            r = num(ctx, v);
            JS_FreeValue(ctx, v);
        }
        else
            r = A(4);
    }
    r = std::min({r, std::fabs(w) / 2, std::fabs(h) / 2});
    o->ctx.move_to(x + r, y);
    o->ctx.arc_to(x + w, y, x + w, y + h, r);
    o->ctx.arc_to(x + w, y + h, x, y + h, r);
    o->ctx.arc_to(x, y + h, x, y, r);
    o->ctx.arc_to(x, y, x + w, y, r);
    o->ctx.close_path();
    return JS_UNDEFINED;
}
CTX_METHOD(c_arc)
{
    CTX_SELF
    o->ctx.arc(A(0), A(1), A(2), A(3), A(4), argc > 5 && JS_ToBool(ctx, argv[5]));
    return JS_UNDEFINED;
}
CTX_METHOD(c_ellipse)
{
    CTX_SELF
    o->ctx.ellipse(A(0), A(1), A(2), A(3), A(4), A(5), A(6), argc > 7 && JS_ToBool(ctx, argv[7]));
    return JS_UNDEFINED;
}
CTX_METHOD(c_arc_to) { CTX_SELF o->ctx.arc_to(A(0), A(1), A(2), A(3), A(4)); return JS_UNDEFINED; }
CTX_METHOD(c_quad) { CTX_SELF o->ctx.quadratic_to(A(0), A(1), A(2), A(3)); return JS_UNDEFINED; }
CTX_METHOD(c_bezier) { CTX_SELF o->ctx.bezier_to(A(0), A(1), A(2), A(3), A(4), A(5)); return JS_UNDEFINED; }
bool evenodd_arg(JSContext *ctx, int argc, JSValueConst *argv)
{
    for (int i = 0; i < argc; ++i)
        if (JS_IsString(argv[i]))
            return str(ctx, argv[i]) == "evenodd";
    return false;
}
CTX_METHOD(c_fill) { CTX_SELF o->ctx.fill(evenodd_arg(ctx, argc, argv)); return JS_UNDEFINED; }
CTX_METHOD(c_stroke) { CTX_SELF o->ctx.stroke(); return JS_UNDEFINED; }
CTX_METHOD(c_clip) { CTX_SELF o->ctx.clip(evenodd_arg(ctx, argc, argv)); return JS_UNDEFINED; }
CTX_METHOD(c_fill_rect) { CTX_SELF o->ctx.fill_rect(A(0), A(1), A(2), A(3)); return JS_UNDEFINED; }
CTX_METHOD(c_stroke_rect) { CTX_SELF o->ctx.stroke_rect(A(0), A(1), A(2), A(3)); return JS_UNDEFINED; }
CTX_METHOD(c_clear_rect) { CTX_SELF o->ctx.clear_rect(A(0), A(1), A(2), A(3)); return JS_UNDEFINED; }
CTX_METHOD(c_draw_image)
{
    CTX_SELF
    if (argc < 3 || !JS_IsObject(argv[0]))
        return JS_UNDEFINED;
    JSValue sidv = JS_GetPropertyStr(ctx, argv[0], "__sid");
    const double sidd = num(ctx, sidv, -1);
    JS_FreeValue(ctx, sidv);
    auto image = o->page->surface(static_cast<int>(sidd));
    if (!image || image->width() == 0 || image->height() == 0)
        return JS_UNDEFINED;
    std::shared_ptr<Surface> copy;
    if (image.get() == &o->ctx.surface())
    {
        copy = std::make_shared<Surface>(*image); // drawing a canvas onto itself
        image = copy;
    }
    const double iw = image->width(), ih = image->height();
    if (argc >= 9)
        o->ctx.draw_image(*image, A(1), A(2), A(3), A(4), A(5), A(6), A(7), A(8));
    else if (argc >= 5)
        o->ctx.draw_image(*image, 0, 0, iw, ih, A(1), A(2), A(3), A(4));
    else
        o->ctx.draw_image(*image, 0, 0, iw, ih, A(1), A(2), iw, ih);
    return JS_UNDEFINED;
}
CTX_METHOD(c_fill_text) { CTX_SELF if (argc >= 3) o->ctx.fill_text(str(ctx, argv[0]), A(1), A(2)); return JS_UNDEFINED; }
CTX_METHOD(c_stroke_text) { CTX_SELF if (argc >= 3) o->ctx.fill_text(str(ctx, argv[0]), A(1), A(2), true); return JS_UNDEFINED; }
CTX_METHOD(c_measure_text)
{
    CTX_SELF
    return JS_NewFloat64(ctx, argc > 0 ? o->ctx.measure_text(str(ctx, argv[0])) : 0);
}
CTX_METHOD(c_get_image_data)
{
    CTX_SELF
    const int w = static_cast<int>(A(2)), h = static_cast<int>(A(3));
    if (w <= 0 || h <= 0 || static_cast<long long>(w) * h > 64 * 1024 * 1024)
        return JS_ThrowRangeError(ctx, "getImageData: invalid size");
    const auto px = o->ctx.get_image_data(static_cast<int>(A(0)), static_cast<int>(A(1)), w, h);
    return JS_NewArrayBufferCopy(ctx, px.data(), px.size());
}
CTX_METHOD(c_put_image_data)
{
    CTX_SELF
    if (argc < 5)
        return JS_UNDEFINED;
    size_t size = 0;
    const std::uint8_t *data = JS_GetArrayBuffer(ctx, &size, argv[0]);
    const int w = static_cast<int>(A(1)), h = static_cast<int>(A(2));
    if (!data || w <= 0 || h <= 0 || size < static_cast<size_t>(w) * h * 4)
        return JS_UNDEFINED;
    o->ctx.put_image_data(data, w, h, static_cast<int>(A(3)), static_cast<int>(A(4)));
    return JS_UNDEFINED;
}
CTX_METHOD(c_reset) { CTX_SELF o->ctx.reset(); return JS_UNDEFINED; }

void gradient_finalizer(JSRuntime *, JSValue v)
{
    delete static_cast<std::shared_ptr<Gradient> *>(JS_GetOpaque(v, g_gradient_class));
}
void pattern_finalizer(JSRuntime *, JSValue v)
{
    delete static_cast<std::shared_ptr<Surface> *>(JS_GetOpaque(v, g_pattern_class));
}
void ctx_finalizer(JSRuntime *, JSValue v) { delete static_cast<CtxObj *>(JS_GetOpaque(v, g_ctx_class)); }

JSValue wrap_gradient(JSContext *ctx, std::shared_ptr<Gradient> g)
{
    JSValue obj = JS_NewObjectClass(ctx, static_cast<int>(g_gradient_class));
    JS_SetOpaque(obj, new std::shared_ptr<Gradient>(std::move(g)));
    return obj;
}

CTX_METHOD(c_linear_gradient)
{
    CTX_SELF
    auto g = std::make_shared<Gradient>();
    g->x0 = A(0), g->y0 = A(1), g->x1 = A(2), g->y1 = A(3);
    return wrap_gradient(ctx, g);
}
CTX_METHOD(c_radial_gradient)
{
    CTX_SELF
    auto g = std::make_shared<Gradient>();
    g->radial = true;
    g->x0 = A(0), g->y0 = A(1), g->r0 = A(2), g->x1 = A(3), g->y1 = A(4), g->r1 = A(5);
    return wrap_gradient(ctx, g);
}
CTX_METHOD(c_pattern)
{
    CTX_SELF
    if (argc < 1 || !JS_IsObject(argv[0]))
        return JS_NULL;
    JSValue sidv = JS_GetPropertyStr(ctx, argv[0], "__sid");
    auto s = o->page->surface(static_cast<int>(num(ctx, sidv, -1)));
    JS_FreeValue(ctx, sidv);
    if (!s)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, static_cast<int>(g_pattern_class));
    JS_SetOpaque(obj, new std::shared_ptr<Surface>(std::make_shared<Surface>(*s)));
    return obj;
}
JSValue g_add_stop(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    auto *g = static_cast<std::shared_ptr<Gradient> *>(JS_GetOpaque2(ctx, this_val, g_gradient_class));
    if (!g || argc < 2)
        return JS_UNDEFINED;
    Color c;
    if (!parse_color(str(ctx, argv[1]), c))
        return JS_ThrowSyntaxError(ctx, "addColorStop: invalid colour");
    (*g)->stops.push_back({std::clamp(A(0), 0.0, 1.0), c});
    return JS_UNDEFINED;
}

// ---- Context2D properties ---------------------------------------------------------------------

JSValue style_get(JSContext *ctx, const Style &s)
{
    if (s.gradient)
        return wrap_gradient(ctx, s.gradient);
    return JS_NewString(ctx, color_string(s.color).c_str());
}
void style_set(JSContext *ctx, Style &s, JSValueConst v)
{
    if (JS_IsString(v))
    {
        Color c;
        if (parse_color(str(ctx, v), c))
            s = Style{c, nullptr, nullptr};
        return;
    }
    if (auto *g = static_cast<std::shared_ptr<Gradient> *>(JS_GetOpaque(v, g_gradient_class)))
    {
        s = Style{};
        s.gradient = *g;
        return;
    }
    if (auto *p = static_cast<std::shared_ptr<Surface> *>(JS_GetOpaque(v, g_pattern_class)))
    {
        s = Style{};
        s.pattern = *p;
    }
}

#define GETTER(name) JSValue name(JSContext *ctx, JSValueConst this_val)
#define SETTER(name) JSValue name(JSContext *ctx, JSValueConst this_val, JSValueConst v)
#define PROP_SELF                                                                                                      \
    CtxObj *o = self(ctx, this_val);                                                                                   \
    if (!o)                                                                                                            \
        return JS_EXCEPTION;
GETTER(p_fill_get) { PROP_SELF return style_get(ctx, o->ctx.state().fill); }
SETTER(p_fill_set) { PROP_SELF style_set(ctx, o->ctx.state().fill, v); return JS_UNDEFINED; }
GETTER(p_stroke_get) { PROP_SELF return style_get(ctx, o->ctx.state().stroke); }
SETTER(p_stroke_set) { PROP_SELF style_set(ctx, o->ctx.state().stroke, v); return JS_UNDEFINED; }
GETTER(p_alpha_get) { PROP_SELF return JS_NewFloat64(ctx, o->ctx.state().alpha); }
SETTER(p_alpha_set)
{
    PROP_SELF
    const double a = num(ctx, v, -1);
    if (a >= 0 && a <= 1)
        o->ctx.state().alpha = a;
    return JS_UNDEFINED;
}
GETTER(p_lw_get) { PROP_SELF return JS_NewFloat64(ctx, o->ctx.state().line_width); }
SETTER(p_lw_set)
{
    PROP_SELF
    const double w = num(ctx, v, -1);
    if (w > 0 && std::isfinite(w))
        o->ctx.state().line_width = w;
    return JS_UNDEFINED;
}
GETTER(p_font_get) { PROP_SELF return JS_NewString(ctx, o->ctx.state().font.c_str()); }
SETTER(p_font_set) { PROP_SELF o->ctx.set_font(str(ctx, v)); return JS_UNDEFINED; }
GETTER(p_align_get) { PROP_SELF return JS_NewString(ctx, o->ctx.state().align.c_str()); }
SETTER(p_align_set) { PROP_SELF o->ctx.state().align = str(ctx, v); return JS_UNDEFINED; }
GETTER(p_baseline_get) { PROP_SELF return JS_NewString(ctx, o->ctx.state().baseline.c_str()); }
SETTER(p_baseline_set) { PROP_SELF o->ctx.state().baseline = str(ctx, v); return JS_UNDEFINED; }
GETTER(p_comp_get) { PROP_SELF return JS_NewString(ctx, o->ctx.state().composite.c_str()); }
SETTER(p_comp_set) { PROP_SELF o->ctx.state().composite = str(ctx, v); return JS_UNDEFINED; }
GETTER(p_smooth_get) { PROP_SELF return JS_NewBool(ctx, o->ctx.state().smoothing); }
SETTER(p_smooth_set) { PROP_SELF o->ctx.state().smoothing = JS_ToBool(ctx, v) > 0; return JS_UNDEFINED; }

const JSCFunctionListEntry kCtxFuncs[] = {
    JS_CFUNC_DEF("save", 0, c_save),
    JS_CFUNC_DEF("restore", 0, c_restore),
    JS_CFUNC_DEF("translate", 2, c_translate),
    JS_CFUNC_DEF("scale", 2, c_scale),
    JS_CFUNC_DEF("rotate", 1, c_rotate),
    JS_CFUNC_DEF("transform", 6, c_transform),
    JS_CFUNC_DEF("setTransform", 6, c_set_transform),
    JS_CFUNC_DEF("resetTransform", 0, c_reset_transform),
    JS_CFUNC_DEF("getTransform", 0, c_get_transform),
    JS_CFUNC_DEF("beginPath", 0, c_begin_path),
    JS_CFUNC_DEF("moveTo", 2, c_move_to),
    JS_CFUNC_DEF("lineTo", 2, c_line_to),
    JS_CFUNC_DEF("closePath", 0, c_close_path),
    JS_CFUNC_DEF("rect", 4, c_rect),
    JS_CFUNC_DEF("roundRect", 5, c_round_rect),
    JS_CFUNC_DEF("arc", 6, c_arc),
    JS_CFUNC_DEF("ellipse", 8, c_ellipse),
    JS_CFUNC_DEF("arcTo", 5, c_arc_to),
    JS_CFUNC_DEF("quadraticCurveTo", 4, c_quad),
    JS_CFUNC_DEF("bezierCurveTo", 6, c_bezier),
    JS_CFUNC_DEF("fill", 0, c_fill),
    JS_CFUNC_DEF("stroke", 0, c_stroke),
    JS_CFUNC_DEF("clip", 0, c_clip),
    JS_CFUNC_DEF("fillRect", 4, c_fill_rect),
    JS_CFUNC_DEF("strokeRect", 4, c_stroke_rect),
    JS_CFUNC_DEF("clearRect", 4, c_clear_rect),
    JS_CFUNC_DEF("drawImage", 9, c_draw_image),
    JS_CFUNC_DEF("fillText", 3, c_fill_text),
    JS_CFUNC_DEF("strokeText", 3, c_stroke_text),
    JS_CFUNC_DEF("_measureText", 1, c_measure_text),
    JS_CFUNC_DEF("_getImageData", 4, c_get_image_data),
    JS_CFUNC_DEF("_putImageData", 5, c_put_image_data),
    JS_CFUNC_DEF("_reset", 0, c_reset),
    JS_CFUNC_DEF("createLinearGradient", 4, c_linear_gradient),
    JS_CFUNC_DEF("createRadialGradient", 6, c_radial_gradient),
    JS_CFUNC_DEF("createPattern", 2, c_pattern),
    JS_CGETSET_DEF("fillStyle", p_fill_get, p_fill_set),
    JS_CGETSET_DEF("strokeStyle", p_stroke_get, p_stroke_set),
    JS_CGETSET_DEF("globalAlpha", p_alpha_get, p_alpha_set),
    JS_CGETSET_DEF("lineWidth", p_lw_get, p_lw_set),
    JS_CGETSET_DEF("font", p_font_get, p_font_set),
    JS_CGETSET_DEF("textAlign", p_align_get, p_align_set),
    JS_CGETSET_DEF("textBaseline", p_baseline_get, p_baseline_set),
    JS_CGETSET_DEF("globalCompositeOperation", p_comp_get, p_comp_set),
    JS_CGETSET_DEF("imageSmoothingEnabled", p_smooth_get, p_smooth_set),
};
const JSCFunctionListEntry kGradientFuncs[] = {JS_CFUNC_DEF("addColorStop", 2, g_add_stop)};

// ---- __ak ------------------------------------------------------------------------------------------

#define AK(name) JSValue name(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv)
#define PAGE WebPage *page = page_of(ctx);

AK(ak_now) { PAGE (void)argc; (void)argv; return JS_NewFloat64(ctx, page->now()); }
AK(ak_log)
{
    PAGE
    page->log(static_cast<int>(arg(ctx, argc, argv, 0)), argc > 1 ? str(ctx, argv[1]) : "");
    return JS_UNDEFINED;
}
AK(ak_new_surface)
{
    PAGE
    return JS_NewInt32(ctx, page->add_surface(std::make_shared<Surface>(static_cast<int>(A(0)), static_cast<int>(A(1)))));
}
AK(ak_resize_surface)
{
    PAGE
    if (auto s = page->surface(static_cast<int>(A(0))))
        s->resize(static_cast<int>(A(1)), static_cast<int>(A(2)));
    return JS_UNDEFINED;
}
AK(ak_free_surface) { PAGE page->free_surface(static_cast<int>(A(0))); return JS_UNDEFINED; }
AK(ak_new_context)
{
    PAGE
    const int sid = static_cast<int>(A(0));
    auto s = page->surface(sid);
    if (!s)
        return JS_NULL;
    JSValue obj = JS_NewObjectClass(ctx, static_cast<int>(g_ctx_class));
    auto *o = new CtxObj(page, sid, s);
    o->ctx.set_font_face(page->font());
    JS_SetOpaque(obj, o);
    return obj;
}
AK(ak_set_display) { PAGE page->Native_set_display(static_cast<int>(A(0))); return JS_UNDEFINED; }
AK(ak_display) { PAGE (void)argc; (void)argv; return JS_NewInt32(ctx, page->Native_display()); }
AK(ak_load_image)
{
    PAGE
    if (argc < 1)
        return JS_NULL;
    const std::string url = str(ctx, argv[0]);
    std::string bytes;
    if (url.rfind("data:", 0) == 0)
    {
        const auto comma = url.find(',');
        if (comma == std::string::npos)
            return JS_NULL;
        const auto raw = base64_decode(url.substr(comma + 1));
        bytes.assign(raw.begin(), raw.end());
    }
    else if (url.rfind("blob:", 0) == 0)
    {
        // blob URLs live in the prelude; read their bytes through it
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue fn = JS_GetPropertyStr(ctx, global, "__akBlobBytes");
        JSValue r = JS_Call(ctx, fn, global, 1, argv);
        size_t size = 0;
        if (const std::uint8_t *d = JS_GetArrayBuffer(ctx, &size, r))
            bytes.assign(reinterpret_cast<const char *>(d), size);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, fn);
        JS_FreeValue(ctx, global);
    }
    else if (auto data = page->read(url))
        bytes = std::move(*data);
    if (bytes.empty())
    {
        page->log(1, "Bild nicht gefunden: " + url);
        return JS_NULL;
    }
    int w = 0, h = 0, n = 0;
    unsigned char *px = stbi_load_from_memory(reinterpret_cast<const unsigned char *>(bytes.data()),
                                              static_cast<int>(bytes.size()), &w, &h, &n, 4);
    if (!px)
    {
        page->log(1, "Bild nicht lesbar: " + url);
        return JS_NULL;
    }
    auto s = std::make_shared<Surface>(w, h);
    std::uint8_t *d = s->data();
    for (std::size_t i = 0, e = static_cast<std::size_t>(w) * h; i < e; ++i)
    {
        const unsigned a = px[i * 4 + 3];
        d[i * 4 + 0] = static_cast<std::uint8_t>((px[i * 4 + 0] * a + 127) / 255);
        d[i * 4 + 1] = static_cast<std::uint8_t>((px[i * 4 + 1] * a + 127) / 255);
        d[i * 4 + 2] = static_cast<std::uint8_t>((px[i * 4 + 2] * a + 127) / 255);
        d[i * 4 + 3] = static_cast<std::uint8_t>(a);
    }
    stbi_image_free(px);
    JSValue r = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, r, 0, JS_NewInt32(ctx, page->add_surface(s)));
    JS_SetPropertyUint32(ctx, r, 1, JS_NewInt32(ctx, w));
    JS_SetPropertyUint32(ctx, r, 2, JS_NewInt32(ctx, h));
    return r;
}
AK(ak_read_text)
{
    PAGE
    if (argc < 1)
        return JS_NULL;
    auto data = page->read(str(ctx, argv[0]));
    if (!data)
        return JS_NULL;
    return JS_NewStringLen(ctx, data->data(), data->size());
}
AK(ak_read_binary)
{
    PAGE
    if (argc < 1)
        return JS_NULL;
    auto data = page->read(str(ctx, argv[0]));
    if (!data)
        return JS_NULL;
    return JS_NewArrayBufferCopy(ctx, reinterpret_cast<const std::uint8_t *>(data->data()), data->size());
}
AK(ak_mime) { (void)argc; return JS_NewString(ctx, argc > 0 ? mime_type(str(ctx, argv[0])) : ""); }
AK(ak_run_script) { PAGE return JS_NewBool(ctx, argc > 0 && page->run_script_file(str(ctx, argv[0]))); }
AK(ak_storage_load)
{
    PAGE (void)argc; (void)argv;
    auto data = fs::read_file(fs::join(page->Native_data_dir(), "localStorage.json"));
    return data ? JS_NewStringLen(ctx, data->data(), data->size()) : JS_NewString(ctx, "{}");
}
AK(ak_storage_save)
{
    PAGE
    if (argc < 1)
        return JS_UNDEFINED;
    fs::make_dirs(page->Native_data_dir());
    if (!fs::write_atomic(fs::join(page->Native_data_dir(), "localStorage.json"), str(ctx, argv[0])))
        page->log(2, "localStorage konnte nicht gespeichert werden");
    return JS_UNDEFINED;
}
AK(ak_utf8)
{
    const std::string s = argc > 0 ? str(ctx, argv[0]) : "";
    return JS_NewArrayBufferCopy(ctx, reinterpret_cast<const std::uint8_t *>(s.data()), s.size());
}
AK(ak_from_utf8)
{
    size_t size = 0;
    const std::uint8_t *d = argc > 0 ? JS_GetArrayBuffer(ctx, &size, argv[0]) : nullptr;
    if (!d)
    {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_NewString(ctx, "");
    }
    return JS_NewStringLen(ctx, reinterpret_cast<const char *>(d), size);
}
// atob/btoa work on "binary strings" (one char per byte, code points 0..255).
AK(ak_atob)
{
    const auto bytes = base64_decode(argc > 0 ? str(ctx, argv[0]) : "");
    std::string out;
    for (std::uint8_t b : bytes)
    {
        if (b < 0x80)
            out += static_cast<char>(b);
        else
        {
            out += static_cast<char>(0xC0 | (b >> 6));
            out += static_cast<char>(0x80 | (b & 63));
        }
    }
    return JS_NewStringLen(ctx, out.data(), out.size());
}
AK(ak_atob_buffer)
{
    const auto bytes = base64_decode(argc > 0 ? str(ctx, argv[0]) : "");
    return JS_NewArrayBufferCopy(ctx, bytes.data(), bytes.size());
}
AK(ak_btoa)
{
    const std::string s = argc > 0 ? str(ctx, argv[0]) : "";
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80)
            bytes.push_back(c);
        else if ((c >> 5) == 6 && i + 1 < s.size())
        {
            const int cp = ((c & 31) << 6) | (s[i + 1] & 63);
            if (cp > 255)
                return JS_ThrowTypeError(ctx, "btoa: character outside Latin-1");
            bytes.push_back(static_cast<std::uint8_t>(cp));
            ++i;
        }
        else
            return JS_ThrowTypeError(ctx, "btoa: character outside Latin-1");
    }
    const std::string out = base64_encode(bytes.data(), bytes.size());
    return JS_NewString(ctx, out.c_str());
}
AK(ak_base64)
{
    size_t size = 0;
    const std::uint8_t *d = argc > 0 ? JS_GetArrayBuffer(ctx, &size, argv[0]) : nullptr;
    const std::string out = d ? base64_encode(d, size) : "";
    return JS_NewString(ctx, out.c_str());
}
AK(ak_reload) { PAGE (void)argc; (void)argv; page->Native_request(false, true); return JS_UNDEFINED; }
AK(ak_exit) { PAGE (void)argc; (void)argv; page->Native_request(true, false); return JS_UNDEFINED; }

// audio, through the host
AK(ak_audio_load)
{
    PAGE
    AudioHost *a = page->Native_audio();
    return JS_NewInt32(ctx, a && argc > 0 ? a->load(str(ctx, argv[0])) : -1);
}
AK(ak_audio_decode)
{
    PAGE
    AudioHost *a = page->Native_audio();
    size_t size = 0;
    const std::uint8_t *d = argc > 0 ? JS_GetArrayBuffer(ctx, &size, argv[0]) : nullptr;
    if (!d)
        JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_NewInt32(ctx, a && d ? a->decode(d, size) : -1);
}
AK(ak_audio_duration)
{
    PAGE
    AudioHost *a = page->Native_audio();
    return JS_NewFloat64(ctx, a ? a->duration(static_cast<int>(A(0))) : 0);
}
AK(ak_audio_play)
{
    PAGE
    AudioHost *a = page->Native_audio();
    if (!a)
        return JS_NewInt32(ctx, -1);
    return JS_NewInt32(ctx, a->play(static_cast<int>(A(0)), argc > 1 && JS_ToBool(ctx, argv[1]) > 0,
                                    static_cast<float>(arg(ctx, argc, argv, 2, 1)), A(3)));
}
AK(ak_audio_stop)
{
    PAGE
    if (AudioHost *a = page->Native_audio())
        a->stop(static_cast<int>(A(0)));
    return JS_UNDEFINED;
}
AK(ak_audio_volume)
{
    PAGE
    if (AudioHost *a = page->Native_audio())
        a->volume(static_cast<int>(A(0)), static_cast<float>(A(1)));
    return JS_UNDEFINED;
}
AK(ak_audio_playing)
{
    PAGE
    AudioHost *a = page->Native_audio();
    return JS_NewBool(ctx, a && a->playing(static_cast<int>(A(0))));
}
AK(ak_audio_time)
{
    PAGE
    AudioHost *a = page->Native_audio();
    return JS_NewFloat64(ctx, a ? a->time(static_cast<int>(A(0))) : 0);
}

const JSCFunctionListEntry kAkFuncs[] = {
    JS_CFUNC_DEF("now", 0, ak_now),
    JS_CFUNC_DEF("log", 2, ak_log),
    JS_CFUNC_DEF("newSurface", 2, ak_new_surface),
    JS_CFUNC_DEF("resizeSurface", 3, ak_resize_surface),
    JS_CFUNC_DEF("freeSurface", 1, ak_free_surface),
    JS_CFUNC_DEF("newContext2D", 1, ak_new_context),
    JS_CFUNC_DEF("setDisplay", 1, ak_set_display),
    JS_CFUNC_DEF("display", 0, ak_display),
    JS_CFUNC_DEF("loadImage", 1, ak_load_image),
    JS_CFUNC_DEF("readText", 1, ak_read_text),
    JS_CFUNC_DEF("readBinary", 1, ak_read_binary),
    JS_CFUNC_DEF("mime", 1, ak_mime),
    JS_CFUNC_DEF("runScript", 1, ak_run_script),
    JS_CFUNC_DEF("storageLoad", 0, ak_storage_load),
    JS_CFUNC_DEF("storageSave", 1, ak_storage_save),
    JS_CFUNC_DEF("utf8", 1, ak_utf8),
    JS_CFUNC_DEF("fromUtf8", 1, ak_from_utf8),
    JS_CFUNC_DEF("atob", 1, ak_atob),
    JS_CFUNC_DEF("atobBuffer", 1, ak_atob_buffer),
    JS_CFUNC_DEF("btoa", 1, ak_btoa),
    JS_CFUNC_DEF("base64", 1, ak_base64),
    JS_CFUNC_DEF("reload", 0, ak_reload),
    JS_CFUNC_DEF("exit", 0, ak_exit),
    JS_CFUNC_DEF("audioLoad", 1, ak_audio_load),
    JS_CFUNC_DEF("audioDecode", 1, ak_audio_decode),
    JS_CFUNC_DEF("audioDuration", 1, ak_audio_duration),
    JS_CFUNC_DEF("audioPlay", 4, ak_audio_play),
    JS_CFUNC_DEF("audioStop", 1, ak_audio_stop),
    JS_CFUNC_DEF("audioVolume", 2, ak_audio_volume),
    JS_CFUNC_DEF("audioPlaying", 1, ak_audio_playing),
    JS_CFUNC_DEF("audioTime", 1, ak_audio_time),
};

const char *kPrelude =
#include "play/html5/prelude.js.inc"
    ;

// What the prelude adds to the native context class (needs ImageData from the prelude).
const char *kPostlude = R"JS(
(function () {
  const P = __ak.Context2DProto;
  P.getImageData = function (x, y, w, h) { return new ImageData(new Uint8ClampedArray(this._getImageData(x, y, w, h)), w, h); };
  P.putImageData = function (d, x, y) { const b = d.data.byteOffset === 0 && d.data.byteLength === d.data.buffer.byteLength ? d.data.buffer : d.data.slice().buffer; this._putImageData(b, d.width, d.height, x, y); };
  P.createImageData = function (w, h) { return w instanceof ImageData ? new ImageData(w.width, w.height) : new ImageData(Math.abs(w | 0), Math.abs(h | 0)); };
  P.measureText = function (t) { const w = this._measureText(String(t)); const px = parseFloat(/(\d+(?:\.\d+)?)px/.exec(this.font)?.[1] || 10); return { width: w, actualBoundingBoxLeft: 0, actualBoundingBoxRight: w, actualBoundingBoxAscent: px * 0.8, actualBoundingBoxDescent: px * 0.2, fontBoundingBoxAscent: px * 0.9, fontBoundingBoxDescent: px * 0.25 }; };
  P.isPointInPath = function () { return false; }; P.isPointInStroke = function () { return false; };
  P.setLineDash = function (d) { this._dash = d; }; P.getLineDash = function () { return this._dash || []; };
  P.drawFocusIfNeeded = function () {}; P.reset = function () { this._reset(); };
  P.getContextAttributes = function () { return { alpha: true, desynchronized: false }; };
  P.lineCap = 'butt'; P.lineJoin = 'miter'; P.miterLimit = 10; P.lineDashOffset = 0;
  P.shadowBlur = 0; P.shadowColor = 'rgba(0, 0, 0, 0)'; P.shadowOffsetX = 0; P.shadowOffsetY = 0;
  P.filter = 'none'; P.direction = 'ltr'; P.imageSmoothingQuality = 'low'; P.letterSpacing = '0px';
  globalThis.CanvasGradient = function CanvasGradient() {}; globalThis.CanvasPattern = function CanvasPattern() {};
})();
)JS";

JSModuleDef *module_loader(JSContext *ctx, const char *name, void *)
{
    WebPage *page = page_of(ctx);
    std::string path = name;
    while (path.rfind("./", 0) == 0)
        path.erase(0, 2);
    auto code = page->read(path);
    if (!code)
    {
        JS_ThrowReferenceError(ctx, "Modul nicht gefunden: %s", name);
        return nullptr;
    }
    JSValue fn = JS_Eval(ctx, code->data(), code->size(), path.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(fn))
        return nullptr;
    auto *m = static_cast<JSModuleDef *>(JS_VALUE_GET_PTR(fn));
    JS_FreeValue(ctx, fn);
    return m;
}

} // namespace

// ---- WebPage -----------------------------------------------------------------------------------------

WebPage::WebPage() = default;

WebPage::~WebPage()
{
    if (ctx_)
        JS_FreeContext(ctx_);
    if (rt_)
        JS_FreeRuntime(rt_);
}

void WebPage::log(int level, const std::string &text)
{
    static const char *names[] = {"", "Warnung: ", "Fehler: "};
    platform::log("[html5] %s%s", names[std::clamp(level, 0, 2)], text.c_str());
    if (level >= 2 && errors_.size() < 100)
        errors_.push_back(text);
}

std::optional<std::string> WebPage::read(const std::string &relative) const
{
    std::string rel = relative;
    while (!rel.empty() && rel[0] == '/')
        rel.erase(0, 1);
    if (rel.empty() || !safe_relative_path(rel))
        return std::nullopt;
    const std::string path = fs::join(options_.root, rel);
    if (!fs::is_file(path))
        return std::nullopt;
    return fs::read_file(path, 512u * 1024 * 1024);
}

int WebPage::add_surface(std::shared_ptr<Surface> s)
{
    if (!free_ids_.empty())
    {
        const int id = free_ids_.back();
        free_ids_.pop_back();
        surfaces_[id] = std::move(s);
        return id;
    }
    surfaces_.push_back(std::move(s));
    return static_cast<int>(surfaces_.size()) - 1;
}

std::shared_ptr<Surface> WebPage::surface(int id) const
{
    return id >= 0 && id < static_cast<int>(surfaces_.size()) ? surfaces_[id] : nullptr;
}

void WebPage::free_surface(int id)
{
    if (id >= 0 && id < static_cast<int>(surfaces_.size()) && surfaces_[id] && id != display_)
    {
        surfaces_[id].reset();
        free_ids_.push_back(id);
    }
}

const Surface *WebPage::display() const { return surface(display_).get(); }

void WebPage::drain_jobs()
{
    JSContext *job_ctx = nullptr;
    for (int i = 0; i < 100000; ++i)
    {
        const int r = JS_ExecutePendingJob(rt_, &job_ctx);
        if (r == 0)
            break;
        if (r < 0)
        {
            JSValue ex = JS_GetException(job_ctx);
            JSValue stack = JS_GetPropertyStr(job_ctx, ex, "stack");
            log(2, "Unbehandelte Ausnahme: " + str(job_ctx, ex) + "\n" + (JS_IsString(stack) ? str(job_ctx, stack) : ""));
            JS_FreeValue(job_ctx, stack);
            JS_FreeValue(job_ctx, ex);
        }
    }
}

bool WebPage::eval(const std::string &code, const std::string &name, bool module)
{
    JSValue r = JS_Eval(ctx_, code.data(), code.size(), name.c_str(), module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL);
    bool ok = !JS_IsException(r);
    if (!ok)
    {
        JSValue ex = JS_GetException(ctx_);
        JSValue stack = JS_GetPropertyStr(ctx_, ex, "stack");
        log(2, name + ": " + str(ctx_, ex) + "\n" + (JS_IsString(stack) ? str(ctx_, stack) : ""));
        JS_FreeValue(ctx_, stack);
        JS_FreeValue(ctx_, ex);
    }
    JS_FreeValue(ctx_, r);
    drain_jobs();
    return ok;
}

bool WebPage::run_script_file(const std::string &relative)
{
    auto code = read(relative);
    if (!code)
    {
        log(2, "Skript nicht gefunden: " + relative);
        return false;
    }
    return eval(*code, relative);
}

namespace
{

// background colour of a CSS rule "<selector> { ... background[-color]: X ... }" in a style sheet
bool css_background(const std::string &css, const char *selector, Color &out)
{
    std::size_t at = 0;
    while ((at = css.find('{', at)) != std::string::npos)
    {
        std::size_t start = css.rfind('}', at);
        start = start == std::string::npos ? 0 : start + 1;
        const std::string sel = lower(css.substr(start, at - start));
        const auto end = css.find('}', at);
        if (end == std::string::npos)
            return false;
        const std::string body = lower(css.substr(at + 1, end - at - 1));
        bool match = false;
        std::size_t p = 0;
        while (p <= sel.size())
        {
            std::size_t q = sel.find(',', p);
            if (q == std::string::npos)
                q = sel.size();
            std::string one = sel.substr(p, q - p);
            one.erase(0, one.find_first_not_of(" \t\r\n"));
            one.erase(one.find_last_not_of(" \t\r\n") + 1);
            if (one == selector)
                match = true;
            p = q + 1;
        }
        if (match)
        {
            for (const char *prop : {"background-color", "background"})
            {
                const auto k = body.find(prop);
                if (k == std::string::npos)
                    continue;
                const auto colon = body.find(':', k);
                if (colon == std::string::npos)
                    continue;
                auto semi = body.find(';', colon);
                std::string value = body.substr(colon + 1, semi == std::string::npos ? std::string::npos : semi - colon - 1);
                // "background: #eee url(...)": the first word that parses
                std::size_t w = 0;
                while (w < value.size())
                {
                    while (w < value.size() && value[w] == ' ')
                        ++w;
                    std::size_t e = value.find(' ', w);
                    if (value.compare(w, 3, "rgb") == 0 || value.compare(w, 3, "hsl") == 0)
                        e = value.find(')', w) + 1;
                    Color c;
                    if (parse_color(value.substr(w, e == std::string::npos ? std::string::npos : e - w), c))
                    {
                        out = c;
                        return true;
                    }
                    if (e == std::string::npos)
                        break;
                    w = e;
                }
            }
        }
        at = end;
    }
    return false;
}

std::string js_quote(const std::string &s)
{
    std::string out = "\"";
    for (unsigned char c : s)
    {
        if (c == '"' || c == '\\')
            out += '\\', out += static_cast<char>(c);
        else if (c == '\n')
            out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c < 0x20)
        {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        }
        else
            out += static_cast<char>(c);
    }
    return out + "\"";
}

} // namespace

void WebPage::parse_html(const std::string &html)
{
    const auto nodes = parse_html_nodes(html);
    std::vector<const HtmlNode *> deferred;
    auto run = [&](const HtmlNode &n) {
        const bool module = n.attrs.count("type") && lower(n.attrs.at("type")) == "module";
        if (n.attrs.count("src"))
        {
            // resolve against the page through the prelude's URL rules
            JSValue global = JS_GetGlobalObject(ctx_);
            JSValue fn = JS_GetPropertyStr(ctx_, global, "__akResolve");
            JSValue s = JS_NewString(ctx_, n.attrs.at("src").c_str());
            JSValue r = JS_Call(ctx_, fn, global, 1, &s);
            const std::string path = str(ctx_, r);
            JS_FreeValue(ctx_, r);
            JS_FreeValue(ctx_, s);
            JS_FreeValue(ctx_, fn);
            JS_FreeValue(ctx_, global);
            if (path.empty())
            {
                log(1, "Externes Skript übersprungen (offline): " + n.attrs.at("src"));
                return;
            }
            if (module)
            {
                auto code = read(path);
                if (code)
                    eval(*code, path, true);
                else
                    log(2, "Modul nicht gefunden: " + path);
            }
            else
                run_script_file(path);
        }
        else
        {
            const std::string type = n.attrs.count("type") ? lower(n.attrs.at("type")) : "";
            if (!type.empty() && type != "text/javascript" && type != "application/javascript" && type != "module")
                return; // templates, JSON, shaders
            eval(n.text, options_.entry + " (inline)", module);
        }
    };
    for (const auto &n : nodes)
    {
        if (n.tag == "style")
        {
            css_background(n.text, "body", page_background) || css_background(n.text, "html", page_background);
            css_background(n.text, "canvas", canvas_background);
            continue;
        }
        if (n.tag == "body")
        {
            if (n.attrs.count("style"))
                css_background("body{" + n.attrs.at("style") + "}", "body", page_background);
            if (n.attrs.count("onload"))
                eval("document.body.onload = function (event) {" + n.attrs.at("onload") + "\n};", "body onload");
            continue;
        }
        if (n.tag == "script")
        {
            const bool module = n.attrs.count("type") && lower(n.attrs.at("type")) == "module";
            if (n.attrs.count("defer") || n.attrs.count("async") || module)
                deferred.push_back(&n);
            else
                run(n);
            continue;
        }
        static const char *kept[] = {"canvas", "img", "div", "span", "p", "audio", "video", "button", "input", "a",
                                     "section", "main", "h1", "h2", "h3", "label", "ul", "li", "title"};
        bool keep = false;
        for (const char *k : kept)
            keep = keep || n.tag == k;
        if (!keep)
            continue;
        if (n.tag == "canvas" && n.attrs.count("style"))
            css_background("canvas{" + n.attrs.at("style") + "}", "canvas", canvas_background);
        if (n.tag == "title")
        {
            eval("document.title = " + js_quote(n.text) + ";", "title");
            continue;
        }
        std::string attrs = "{";
        for (const auto &[k, v] : n.attrs)
            attrs += js_quote(k) + ":" + js_quote(v) + ",";
        attrs += "}";
        eval("__akAddElement(" + js_quote(n.tag) + "," + attrs + ")", "html");
    }
    for (const HtmlNode *n : deferred)
        run(*n);
}

bool WebPage::open(const PageOptions &options, std::string &error)
{
    options_ = options;
    const auto html = read(options.entry);
    if (!html)
    {
        error = "Die Startseite fehlt: " + options.entry;
        return false;
    }
    base_dir_ = fs::parent(options.entry);
    if (!base_dir_.empty() && base_dir_ != ".")
        base_dir_ += "/";
    else
        base_dir_.clear();
    if (!options.font.empty() && !font_.load(options.font))
        log(1, "Schrift nicht lesbar: " + options.font);
    rt_ = JS_NewRuntime();
    if (!rt_)
    {
        error = "QuickJS konnte nicht starten";
        return false;
    }
    JS_SetMemoryLimit(rt_, static_cast<size_t>(1536) * 1024 * 1024);
    JS_SetMaxStackSize(rt_, 4 * 1024 * 1024);
    ctx_ = JS_NewContext(rt_);
    if (!ctx_)
    {
        error = "QuickJS konnte nicht starten";
        return false;
    }
    JS_SetContextOpaque(ctx_, this);
    JS_SetModuleLoaderFunc(rt_, nullptr, module_loader, nullptr);

    // classes (ids are process-wide; the class itself is per runtime)
    JS_NewClassID(rt_, &g_ctx_class);
    JS_NewClassID(rt_, &g_gradient_class);
    JS_NewClassID(rt_, &g_pattern_class);
    JSClassDef ctx_def{};
    ctx_def.class_name = "CanvasRenderingContext2D";
    ctx_def.finalizer = ctx_finalizer;
    JS_NewClass(rt_, g_ctx_class, &ctx_def);
    JSClassDef grad_def{};
    grad_def.class_name = "CanvasGradient";
    grad_def.finalizer = gradient_finalizer;
    JS_NewClass(rt_, g_gradient_class, &grad_def);
    JSClassDef pat_def{};
    pat_def.class_name = "CanvasPattern";
    pat_def.finalizer = pattern_finalizer;
    JS_NewClass(rt_, g_pattern_class, &pat_def);
    JSValue ctx_proto = JS_NewObject(ctx_);
    JS_SetPropertyFunctionList(ctx_, ctx_proto, kCtxFuncs, sizeof kCtxFuncs / sizeof kCtxFuncs[0]);
    JS_SetClassProto(ctx_, g_ctx_class, JS_DupValue(ctx_, ctx_proto));
    JSValue grad_proto = JS_NewObject(ctx_);
    JS_SetPropertyFunctionList(ctx_, grad_proto, kGradientFuncs, 1);
    JS_SetClassProto(ctx_, g_gradient_class, grad_proto);
    JS_SetClassProto(ctx_, g_pattern_class, JS_NewObject(ctx_));

    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue ak = JS_NewObject(ctx_);
    JS_SetPropertyFunctionList(ctx_, ak, kAkFuncs, sizeof kAkFuncs / sizeof kAkFuncs[0]);
    JS_SetPropertyStr(ctx_, ak, "Context2DProto", ctx_proto);
    JS_SetPropertyStr(ctx_, ak, "baseDir", JS_NewString(ctx_, base_dir_.c_str()));
    JS_SetPropertyStr(ctx_, ak, "entry", JS_NewString(ctx_, options.entry.c_str()));
    JS_SetPropertyStr(ctx_, ak, "viewWidth", JS_NewInt32(ctx_, options.view_width));
    JS_SetPropertyStr(ctx_, ak, "viewHeight", JS_NewInt32(ctx_, options.view_height));
    JS_SetPropertyStr(ctx_, global, "__ak", ak);
    JS_FreeValue(ctx_, global);

    if (!eval(kPrelude, "akeno-prelude.js") || !eval(kPostlude, "akeno-postlude.js"))
    {
        error = "Die HTML5-Umgebung konnte nicht starten: " + (errors_.empty() ? std::string("?") : errors_.back());
        return false;
    }
    log(0, "Seite " + options.entry + " (" + std::to_string(html->size()) + " Bytes)");
    parse_html(*html);
    eval("__akLoaded()", "load");
    return true;
}

void WebPage::frame(double now_ms)
{
    now_ = now_ms;
    ++frames_;
    JSValue global = JS_GetGlobalObject(ctx_);
    JSValue fn = JS_GetPropertyStr(ctx_, global, "__akFrame");
    JSValue t = JS_NewFloat64(ctx_, now_ms);
    JSValue r = JS_Call(ctx_, fn, global, 1, &t);
    if (JS_IsException(r))
    {
        JSValue ex = JS_GetException(ctx_);
        log(2, "Frame: " + str(ctx_, ex));
        JS_FreeValue(ctx_, ex);
    }
    JS_FreeValue(ctx_, r);
    JS_FreeValue(ctx_, t);
    JS_FreeValue(ctx_, fn);
    JS_FreeValue(ctx_, global);
    drain_jobs();
}

void WebPage::key(bool down, const std::string &code, bool from_pad)
{
    eval(std::string("__akKey(") + (down ? "true," : "false,") + js_quote(code) + (from_pad ? ",true)" : ",false)"), "input");
}

void WebPage::mouse(const char *type, double x, double y, int button)
{
    char buf[160];
    std::snprintf(buf, sizeof buf, "__akMouse(\"%s\",%.2f,%.2f,%d)", type, x, y, button);
    eval(buf, "input");
}

void WebPage::pad(int index, bool connected, const float *buttons, const float *axes)
{
    std::string code = "__akPad(" + std::to_string(index) + "," + (connected ? "true" : "false") + ",[";
    char buf[32];
    for (int i = 0; connected && i < 17; ++i)
    {
        std::snprintf(buf, sizeof buf, "%s%.3f", i ? "," : "", buttons[i]);
        code += buf;
    }
    code += "],[";
    for (int i = 0; connected && i < 4; ++i)
    {
        std::snprintf(buf, sizeof buf, "%s%.3f", i ? "," : "", axes[i]);
        code += buf;
    }
    code += "])";
    eval(code, "input");
}

void WebPage::close()
{
    if (ctx_)
        eval("__akBeforeExit()", "exit");
}

} // namespace akeno::html5
