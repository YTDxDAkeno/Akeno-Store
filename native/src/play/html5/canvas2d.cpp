// Akeno Gaming Hub - HTML5 runtime: software CanvasRenderingContext2D (see canvas2d.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later
#include "play/html5/canvas2d.hpp"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_truetype.h"
#pragma GCC diagnostic pop

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

namespace akeno::html5
{

// ---- colours -------------------------------------------------------------------------------------

namespace
{

struct Named
{
    const char *name;
    std::uint32_t rgb;
};
// CSS Color Module 4 named colours.
const Named kNamed[] = {
    {"aliceblue", 0xf0f8ff}, {"antiquewhite", 0xfaebd7}, {"aqua", 0x00ffff}, {"aquamarine", 0x7fffd4},
    {"azure", 0xf0ffff}, {"beige", 0xf5f5dc}, {"bisque", 0xffe4c4}, {"black", 0x000000},
    {"blanchedalmond", 0xffebcd}, {"blue", 0x0000ff}, {"blueviolet", 0x8a2be2}, {"brown", 0xa52a2a},
    {"burlywood", 0xdeb887}, {"cadetblue", 0x5f9ea0}, {"chartreuse", 0x7fff00}, {"chocolate", 0xd2691e},
    {"coral", 0xff7f50}, {"cornflowerblue", 0x6495ed}, {"cornsilk", 0xfff8dc}, {"crimson", 0xdc143c},
    {"cyan", 0x00ffff}, {"darkblue", 0x00008b}, {"darkcyan", 0x008b8b}, {"darkgoldenrod", 0xb8860b},
    {"darkgray", 0xa9a9a9}, {"darkgreen", 0x006400}, {"darkgrey", 0xa9a9a9}, {"darkkhaki", 0xbdb76b},
    {"darkmagenta", 0x8b008b}, {"darkolivegreen", 0x556b2f}, {"darkorange", 0xff8c00}, {"darkorchid", 0x9932cc},
    {"darkred", 0x8b0000}, {"darksalmon", 0xe9967a}, {"darkseagreen", 0x8fbc8f}, {"darkslateblue", 0x483d8b},
    {"darkslategray", 0x2f4f4f}, {"darkslategrey", 0x2f4f4f}, {"darkturquoise", 0x00ced1}, {"darkviolet", 0x9400d3},
    {"deeppink", 0xff1493}, {"deepskyblue", 0x00bfff}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
    {"dodgerblue", 0x1e90ff}, {"firebrick", 0xb22222}, {"floralwhite", 0xfffaf0}, {"forestgreen", 0x228b22},
    {"fuchsia", 0xff00ff}, {"gainsboro", 0xdcdcdc}, {"ghostwhite", 0xf8f8ff}, {"gold", 0xffd700},
    {"goldenrod", 0xdaa520}, {"gray", 0x808080}, {"green", 0x008000}, {"greenyellow", 0xadff2f},
    {"grey", 0x808080}, {"honeydew", 0xf0fff0}, {"hotpink", 0xff69b4}, {"indianred", 0xcd5c5c},
    {"indigo", 0x4b0082}, {"ivory", 0xfffff0}, {"khaki", 0xf0e68c}, {"lavender", 0xe6e6fa},
    {"lavenderblush", 0xfff0f5}, {"lawngreen", 0x7cfc00}, {"lemonchiffon", 0xfffacd}, {"lightblue", 0xadd8e6},
    {"lightcoral", 0xf08080}, {"lightcyan", 0xe0ffff}, {"lightgoldenrodyellow", 0xfafad2}, {"lightgray", 0xd3d3d3},
    {"lightgreen", 0x90ee90}, {"lightgrey", 0xd3d3d3}, {"lightpink", 0xffb6c1}, {"lightsalmon", 0xffa07a},
    {"lightseagreen", 0x20b2aa}, {"lightskyblue", 0x87cefa}, {"lightslategray", 0x778899},
    {"lightslategrey", 0x778899}, {"lightsteelblue", 0xb0c4de}, {"lightyellow", 0xffffe0}, {"lime", 0x00ff00},
    {"limegreen", 0x32cd32}, {"linen", 0xfaf0e6}, {"magenta", 0xff00ff}, {"maroon", 0x800000},
    {"mediumaquamarine", 0x66cdaa}, {"mediumblue", 0x0000cd}, {"mediumorchid", 0xba55d3},
    {"mediumpurple", 0x9370db}, {"mediumseagreen", 0x3cb371}, {"mediumslateblue", 0x7b68ee},
    {"mediumspringgreen", 0x00fa9a}, {"mediumturquoise", 0x48d1cc}, {"mediumvioletred", 0xc71585},
    {"midnightblue", 0x191970}, {"mintcream", 0xf5fffa}, {"mistyrose", 0xffe4e1}, {"moccasin", 0xffe4b5},
    {"navajowhite", 0xffdead}, {"navy", 0x000080}, {"oldlace", 0xfdf5e6}, {"olive", 0x808000},
    {"olivedrab", 0x6b8e23}, {"orange", 0xffa500}, {"orangered", 0xff4500}, {"orchid", 0xda70d6},
    {"palegoldenrod", 0xeee8aa}, {"palegreen", 0x98fb98}, {"paleturquoise", 0xafeeee},
    {"palevioletred", 0xdb7093}, {"papayawhip", 0xffefd5}, {"peachpuff", 0xffdab9}, {"peru", 0xcd853f},
    {"pink", 0xffc0cb}, {"plum", 0xdda0dd}, {"powderblue", 0xb0e0e6}, {"purple", 0x800080},
    {"rebeccapurple", 0x663399}, {"red", 0xff0000}, {"rosybrown", 0xbc8f8f}, {"royalblue", 0x4169e1},
    {"saddlebrown", 0x8b4513}, {"salmon", 0xfa8072}, {"sandybrown", 0xf4a460}, {"seagreen", 0x2e8b57},
    {"seashell", 0xfff5ee}, {"sienna", 0xa0522d}, {"silver", 0xc0c0c0}, {"skyblue", 0x87ceeb},
    {"slateblue", 0x6a5acd}, {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xfffafa},
    {"springgreen", 0x00ff7f}, {"steelblue", 0x4682b4}, {"tan", 0xd2b48c}, {"teal", 0x008080},
    {"thistle", 0xd8bfd8}, {"tomato", 0xff6347}, {"turquoise", 0x40e0d0}, {"violet", 0xee82ee},
    {"wheat", 0xf5deb3}, {"white", 0xffffff}, {"whitesmoke", 0xf5f5f5}, {"yellow", 0xffff00},
    {"yellowgreen", 0x9acd32},
};

int hex(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

float clamp01(double v) { return static_cast<float>(v < 0 ? 0 : v > 1 ? 1 : v); }

// The numbers inside "name(...)", separated by commas, spaces or "/"; percent marked.
bool numbers(const std::string &inside, std::vector<std::pair<double, bool>> &out)
{
    const char *p = inside.c_str();
    while (*p)
    {
        while (*p == ' ' || *p == ',' || *p == '/' || *p == '\t')
            ++p;
        if (!*p)
            break;
        char *end = nullptr;
        double v = std::strtod(p, &end);
        if (end == p)
            return false;
        p = end;
        bool percent = false;
        if (*p == '%')
            percent = true, ++p;
        else if (std::strncmp(p, "deg", 3) == 0)
            p += 3;
        out.push_back({v, percent});
    }
    return true;
}

double hue_to_rgb(double p, double q, double t)
{
    if (t < 0)
        t += 1;
    if (t > 1)
        t -= 1;
    if (t < 1.0 / 6)
        return p + (q - p) * 6 * t;
    if (t < 0.5)
        return q;
    if (t < 2.0 / 3)
        return p + (q - p) * (2.0 / 3 - t) * 6;
    return p;
}

} // namespace

bool parse_color(const std::string &input, Color &out)
{
    std::string s;
    for (char c : input)
        if (!std::isspace(static_cast<unsigned char>(c)) || (!s.empty() && s.back() != ' '))
            s += static_cast<char>(std::tolower(static_cast<unsigned char>(std::isspace(static_cast<unsigned char>(c)) ? ' ' : c)));
    while (!s.empty() && s.back() == ' ')
        s.pop_back();
    if (s.empty())
        return false;
    if (s[0] == '#')
    {
        const std::string h = s.substr(1);
        int v[8];
        for (std::size_t i = 0; i < h.size() && i < 8; ++i)
            if ((v[i] = hex(h[i])) < 0)
                return false;
        if (h.size() == 3 || h.size() == 4)
        {
            out = {v[0] * 17 / 255.f, v[1] * 17 / 255.f, v[2] * 17 / 255.f, h.size() == 4 ? v[3] * 17 / 255.f : 1.f};
            return true;
        }
        if (h.size() == 6 || h.size() == 8)
        {
            out = {(v[0] * 16 + v[1]) / 255.f, (v[2] * 16 + v[3]) / 255.f, (v[4] * 16 + v[5]) / 255.f,
                   h.size() == 8 ? (v[6] * 16 + v[7]) / 255.f : 1.f};
            return true;
        }
        return false;
    }
    if (s == "transparent")
    {
        out = {0, 0, 0, 0};
        return true;
    }
    const auto open = s.find('(');
    if (open != std::string::npos && s.back() == ')')
    {
        std::string name = s.substr(0, open);
        while (!name.empty() && name.back() == ' ')
            name.pop_back();
        std::vector<std::pair<double, bool>> n;
        if (!numbers(s.substr(open + 1, s.size() - open - 2), n) || n.size() < 3 || n.size() > 4)
            return false;
        const double alpha = n.size() == 4 ? (n[3].second ? n[3].first / 100 : n[3].first) : 1;
        if (name == "rgb" || name == "rgba")
        {
            auto channel = [](const std::pair<double, bool> &v) { return clamp01(v.second ? v.first / 100 : v.first / 255); };
            out = {channel(n[0]), channel(n[1]), channel(n[2]), clamp01(alpha)};
            return true;
        }
        if (name == "hsl" || name == "hsla")
        {
            double h = std::fmod(n[0].first, 360) / 360;
            if (h < 0)
                h += 1;
            const double sat = clamp01(n[1].first / 100), light = clamp01(n[2].first / 100);
            if (sat == 0)
            {
                out = {static_cast<float>(light), static_cast<float>(light), static_cast<float>(light), clamp01(alpha)};
                return true;
            }
            const double q = light < 0.5 ? light * (1 + sat) : light + sat - light * sat, p = 2 * light - q;
            out = {clamp01(hue_to_rgb(p, q, h + 1.0 / 3)), clamp01(hue_to_rgb(p, q, h)), clamp01(hue_to_rgb(p, q, h - 1.0 / 3)),
                   clamp01(alpha)};
            return true;
        }
        return false;
    }
    for (const auto &named : kNamed)
        if (s == named.name)
        {
            out = {((named.rgb >> 16) & 255) / 255.f, ((named.rgb >> 8) & 255) / 255.f, (named.rgb & 255) / 255.f, 1};
            return true;
        }
    return false;
}

std::string color_string(const Color &c)
{
    char text[64];
    const int r = static_cast<int>(std::lround(c.r * 255)), g = static_cast<int>(std::lround(c.g * 255)),
              b = static_cast<int>(std::lround(c.b * 255));
    if (c.a >= 1)
        std::snprintf(text, sizeof text, "#%02x%02x%02x", r, g, b);
    else
        std::snprintf(text, sizeof text, "rgba(%d, %d, %d, %g)", r, g, b, std::round(c.a * 1000) / 1000);
    return text;
}

// ---- matrix, surface ---------------------------------------------------------------------------

Matrix Matrix::operator*(const Matrix &m) const
{
    return {a * m.a + c * m.b, b * m.a + d * m.b, a * m.c + c * m.d, b * m.c + d * m.d, a * m.e + c * m.f + e,
            b * m.e + d * m.f + f};
}

void Matrix::apply(double x, double y, double &ox, double &oy) const
{
    ox = a * x + c * y + e;
    oy = b * x + d * y + f;
}

bool Matrix::invert(Matrix &out) const
{
    const double det = a * d - b * c;
    if (std::fabs(det) < 1e-12)
        return false;
    out.a = d / det;
    out.b = -b / det;
    out.c = -c / det;
    out.d = a / det;
    out.e = (c * f - d * e) / det;
    out.f = (b * e - a * f) / det;
    return true;
}

void Surface::resize(int w, int h)
{
    w_ = std::max(0, std::min(w, 8192));
    h_ = std::max(0, std::min(h, 8192));
    px_.assign(static_cast<std::size_t>(w_) * h_ * 4, 0);
}

// ---- font ------------------------------------------------------------------------------------------

namespace
{

// UTF-8 to code points (invalid bytes become U+FFFD).
std::vector<int> codepoints(const std::string &s)
{
    std::vector<int> out;
    for (std::size_t i = 0; i < s.size();)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int cp = 0xFFFD, len = 1;
        if (c < 0x80)
            cp = c;
        else if ((c >> 5) == 6 && i + 1 < s.size())
            cp = ((c & 31) << 6) | (s[i + 1] & 63), len = 2;
        else if ((c >> 4) == 14 && i + 2 < s.size())
            cp = ((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63), len = 3;
        else if ((c >> 3) == 30 && i + 3 < s.size())
            cp = ((c & 7) << 18) | ((s[i + 1] & 63) << 12) | ((s[i + 2] & 63) << 6) | (s[i + 3] & 63), len = 4;
        out.push_back(cp);
        i += len;
    }
    return out;
}

const stbtt_fontinfo *fontinfo(const Font &f) { return static_cast<const stbtt_fontinfo *>(f.info()); }

} // namespace

bool Font::load(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    data_.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    auto info = std::make_shared<stbtt_fontinfo>();
    if (data_.empty() || !stbtt_InitFont(info.get(), data_.data(), stbtt_GetFontOffsetForIndex(data_.data(), 0)))
    {
        data_.clear();
        return false;
    }
    info_ = std::static_pointer_cast<void>(info);
    return true;
}

double Font::advance(const std::string &utf8, double px) const
{
    if (!loaded())
        return utf8.size() * px * 0.5;
    const auto *info = fontinfo(*this);
    const float scale = stbtt_ScaleForMappingEmToPixels(info, static_cast<float>(px));
    double x = 0;
    const auto cps = codepoints(utf8);
    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(info, cps[i], &adv, &lsb);
        x += adv * scale;
        if (i + 1 < cps.size())
            x += stbtt_GetCodepointKernAdvance(info, cps[i], cps[i + 1]) * scale;
    }
    return x;
}

double Font::ascent(double px) const
{
    if (!loaded())
        return px * 0.8;
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(fontinfo(*this), &asc, &desc, &gap);
    return asc * stbtt_ScaleForMappingEmToPixels(fontinfo(*this), static_cast<float>(px));
}

double Font::descent(double px) const
{
    if (!loaded())
        return -px * 0.2;
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(fontinfo(*this), &asc, &desc, &gap);
    return desc * stbtt_ScaleForMappingEmToPixels(fontinfo(*this), static_cast<float>(px));
}

// ---- painting --------------------------------------------------------------------------------------

namespace
{

// Premultiplied source colour per device pixel.
struct Paint
{
    float solid[4] = {0, 0, 0, 0};
    const Gradient *gradient = nullptr;
    float lut[256][4];
    Matrix inverse; // device -> gradient / pattern / image space
    const Surface *image = nullptr;
    bool repeat = false, smooth = true;
    double sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0; // image source rectangle

    void set_color(const Color &c)
    {
        solid[0] = c.r * c.a;
        solid[1] = c.g * c.a;
        solid[2] = c.b * c.a;
        solid[3] = c.a;
    }

    void build_lut()
    {
        auto stops = gradient->stops;
        std::stable_sort(stops.begin(), stops.end(), [](auto &l, auto &r) { return l.offset < r.offset; });
        for (int i = 0; i < 256; ++i)
        {
            const double t = i / 255.0;
            Color c{0, 0, 0, 0};
            if (!stops.empty())
            {
                if (t <= stops.front().offset)
                    c = stops.front().color;
                else if (t >= stops.back().offset)
                    c = stops.back().color;
                else
                    for (std::size_t k = 0; k + 1 < stops.size(); ++k)
                        if (t >= stops[k].offset && t <= stops[k + 1].offset)
                        {
                            const double span = stops[k + 1].offset - stops[k].offset;
                            const float u = span > 0 ? static_cast<float>((t - stops[k].offset) / span) : 0.f;
                            const Color &a = stops[k].color, &b = stops[k + 1].color;
                            c = {a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u, a.a + (b.a - a.a) * u};
                            break;
                        }
            }
            lut[i][0] = c.r * c.a;
            lut[i][1] = c.g * c.a;
            lut[i][2] = c.b * c.a;
            lut[i][3] = c.a;
        }
    }

    static void texel(const Surface &s, int x, int y, float out[4])
    {
        const std::uint8_t *p = s.data() + (static_cast<std::size_t>(y) * s.width() + x) * 4;
        out[0] = p[0] / 255.f;
        out[1] = p[1] / 255.f;
        out[2] = p[2] / 255.f;
        out[3] = p[3] / 255.f;
    }

    void fetch(int x, int y, float out[4]) const
    {
        if (image)
        {
            double u, v;
            inverse.apply(x + 0.5, y + 0.5, u, v);
            const int w = image->width(), h = image->height();
            if (repeat)
            {
                u = std::fmod(u, w);
                v = std::fmod(v, h);
                if (u < 0)
                    u += w;
                if (v < 0)
                    v += h;
                texel(*image, std::min(w - 1, static_cast<int>(u)), std::min(h - 1, static_cast<int>(v)), out);
                return;
            }
            if (!smooth)
            {
                const int ix = static_cast<int>(std::clamp(std::floor(u), sx0, sx1 - 1));
                const int iy = static_cast<int>(std::clamp(std::floor(v), sy0, sy1 - 1));
                texel(*image, ix, iy, out);
                return;
            }
            u = std::clamp(u - 0.5, sx0, sx1 - 1);
            v = std::clamp(v - 0.5, sy0, sy1 - 1);
            const int x0 = static_cast<int>(u), y0 = static_cast<int>(v);
            const int x1 = std::min(x0 + 1, static_cast<int>(sx1) - 1), y1 = std::min(y0 + 1, static_cast<int>(sy1) - 1);
            const float fx = static_cast<float>(u - x0), fy = static_cast<float>(v - y0);
            float a[4], b[4], c[4], d[4];
            texel(*image, x0, y0, a);
            texel(*image, x1, y0, b);
            texel(*image, x0, y1, c);
            texel(*image, x1, y1, d);
            for (int i = 0; i < 4; ++i)
                out[i] = (a[i] * (1 - fx) + b[i] * fx) * (1 - fy) + (c[i] * (1 - fx) + d[i] * fx) * fy;
            return;
        }
        if (gradient)
        {
            double gx, gy;
            inverse.apply(x + 0.5, y + 0.5, gx, gy);
            double t = 0;
            const Gradient &g = *gradient;
            if (!g.radial)
            {
                const double dx = g.x1 - g.x0, dy = g.y1 - g.y0, len = dx * dx + dy * dy;
                t = len > 0 ? ((gx - g.x0) * dx + (gy - g.y0) * dy) / len : 0;
            }
            else
            {
                // Common case of concentric or nearly concentric circles: distance from the end centre.
                const double cx = g.x1, cy = g.y1, dist = std::hypot(gx - cx, gy - cy);
                const double span = g.r1 - g.r0;
                t = span != 0 ? (dist - g.r0) / span : 0;
            }
            const int i = static_cast<int>(std::clamp(t, 0.0, 1.0) * 255 + 0.5);
            std::memcpy(out, lut[i], sizeof(float) * 4);
            return;
        }
        std::memcpy(out, solid, sizeof solid);
    }
};

enum class Op
{
    SourceOver,
    Lighter,
    DestinationOut,
    Copy,
    DestinationIn,
    SourceAtop,
    DestinationOver,
};

Op op_from(const std::string &s)
{
    if (s == "lighter")
        return Op::Lighter;
    if (s == "destination-out")
        return Op::DestinationOut;
    if (s == "copy")
        return Op::Copy;
    if (s == "destination-in")
        return Op::DestinationIn;
    if (s == "source-atop")
        return Op::SourceAtop;
    if (s == "destination-over")
        return Op::DestinationOver;
    return Op::SourceOver;
}

inline void blend(std::uint8_t *d, const float s[4], float cov, Op op)
{
    float dst[4] = {d[0] / 255.f, d[1] / 255.f, d[2] / 255.f, d[3] / 255.f};
    float src[4] = {s[0] * cov, s[1] * cov, s[2] * cov, s[3] * cov};
    float r[4];
    switch (op)
    {
    case Op::Lighter:
        for (int i = 0; i < 4; ++i)
            r[i] = std::min(1.f, dst[i] + src[i]);
        break;
    case Op::DestinationOut:
        for (int i = 0; i < 4; ++i)
            r[i] = dst[i] * (1 - src[3]);
        break;
    case Op::Copy:
        for (int i = 0; i < 4; ++i)
            r[i] = src[i] + dst[i] * (1 - cov);
        break;
    case Op::DestinationIn:
        for (int i = 0; i < 4; ++i)
            r[i] = dst[i] * (1 - cov + cov * s[3]);
        break;
    case Op::SourceAtop:
        for (int i = 0; i < 3; ++i)
            r[i] = src[i] * dst[3] + dst[i] * (1 - src[3]);
        r[3] = dst[3];
        break;
    case Op::DestinationOver:
        for (int i = 0; i < 4; ++i)
            r[i] = dst[i] + src[i] * (1 - dst[3]);
        break;
    default:
        for (int i = 0; i < 4; ++i)
            r[i] = src[i] + dst[i] * (1 - src[3]);
        break;
    }
    for (int i = 0; i < 4; ++i)
        d[i] = static_cast<std::uint8_t>(std::clamp(r[i], 0.f, 1.f) * 255.f + 0.5f);
}

double device_scale(const Matrix &m) { return std::sqrt(std::fabs(m.a * m.d - m.b * m.c)); }

} // namespace

// ---- context state ---------------------------------------------------------------------------

void Context2D::reset()
{
    state_ = State{};
    stack_.clear();
    path_.clear();
    if (surface_)
        surface_->clear();
}

void Context2D::save()
{
    if (stack_.size() < 512)
        stack_.push_back(state_);
}

void Context2D::restore()
{
    if (stack_.empty())
        return;
    state_ = std::move(stack_.back());
    stack_.pop_back();
}

void Context2D::translate(double x, double y) { transform({1, 0, 0, 1, x, y}); }
void Context2D::scale(double x, double y) { transform({x, 0, 0, y, 0, 0}); }
void Context2D::rotate(double angle) { transform({std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle), 0, 0}); }

void Context2D::set_font(const std::string &css)
{
    // "[style] [weight] <size>px[/line-height] <family>"
    const auto px = css.find("px");
    if (px == std::string::npos)
    {
        const auto pt = css.find("pt");
        if (pt == std::string::npos)
            return;
        std::size_t start = pt;
        while (start > 0 && (std::isdigit(static_cast<unsigned char>(css[start - 1])) || css[start - 1] == '.'))
            --start;
        const double v = std::atof(css.substr(start, pt - start).c_str());
        if (v > 0)
            state_.font_px = v * 4.0 / 3, state_.font = css;
        return;
    }
    std::size_t start = px;
    while (start > 0 && (std::isdigit(static_cast<unsigned char>(css[start - 1])) || css[start - 1] == '.'))
        --start;
    const double v = std::atof(css.substr(start, px - start).c_str());
    if (v > 0)
    {
        state_.font_px = v;
        state_.font = css;
    }
}

// ---- paths --------------------------------------------------------------------------------------

void Context2D::begin_path() { path_.clear(); }

void Context2D::move_to(double x, double y)
{
    SubPath sp;
    double dx, dy;
    state_.m.apply(x, y, dx, dy);
    sp.pts.push_back({dx, dy});
    path_.push_back(std::move(sp));
}

void Context2D::add_point(double x, double y)
{
    if (path_.empty() || path_.back().closed)
    {
        if (!path_.empty() && path_.back().closed && !path_.back().pts.empty())
        {
            // after closePath the next segment starts at the closed subpath's first point
            SubPath sp;
            sp.pts.push_back(path_.back().pts.front());
            path_.push_back(std::move(sp));
        }
        else
        {
            move_to(x, y);
            return;
        }
    }
    double dx, dy;
    state_.m.apply(x, y, dx, dy);
    path_.back().pts.push_back({dx, dy});
}

void Context2D::line_to(double x, double y) { add_point(x, y); }

void Context2D::close_path()
{
    if (!path_.empty() && !path_.back().pts.empty())
        path_.back().closed = true;
}

void Context2D::rect(double x, double y, double w, double h)
{
    move_to(x, y);
    line_to(x + w, y);
    line_to(x + w, y + h);
    line_to(x, y + h);
    close_path();
}

void Context2D::ellipse(double x, double y, double rx, double ry, double rot, double a0, double a1, bool ccw)
{
    if (rx < 0 || ry < 0)
        return;
    const double two_pi = 2 * M_PI;
    double sweep;
    if (!ccw)
    {
        sweep = a1 - a0;
        if (sweep >= two_pi)
            sweep = two_pi;
        else
        {
            sweep = std::fmod(sweep, two_pi);
            if (sweep < 0)
                sweep += two_pi;
        }
    }
    else
    {
        sweep = a1 - a0;
        if (sweep <= -two_pi)
            sweep = -two_pi;
        else
        {
            sweep = std::fmod(sweep, two_pi);
            if (sweep > 0)
                sweep -= two_pi;
        }
    }
    const double r_dev = std::max(rx, ry) * device_scale(state_.m);
    int n = static_cast<int>(std::ceil(std::fabs(sweep) / two_pi * std::clamp(r_dev * 1.5, 16.0, 512.0)));
    n = std::max(n, 1);
    const double cr = std::cos(rot), sr = std::sin(rot);
    for (int i = 0; i <= n; ++i)
    {
        const double t = a0 + sweep * i / n;
        const double ex = rx * std::cos(t), ey = ry * std::sin(t);
        add_point(x + ex * cr - ey * sr, y + ex * sr + ey * cr);
    }
}

void Context2D::arc(double x, double y, double r, double a0, double a1, bool ccw) { ellipse(x, y, r, r, 0, a0, a1, ccw); }

void Context2D::quadratic_to(double cx, double cy, double x, double y)
{
    // current point in user space
    Matrix inv;
    if (!state_.m.invert(inv))
        return;
    if (path_.empty() || path_.back().pts.empty())
        move_to(cx, cy);
    double px, py;
    inv.apply(path_.back().pts.back().x, path_.back().pts.back().y, px, py);
    const int n = 16;
    for (int i = 1; i <= n; ++i)
    {
        const double t = static_cast<double>(i) / n, u = 1 - t;
        add_point(u * u * px + 2 * u * t * cx + t * t * x, u * u * py + 2 * u * t * cy + t * t * y);
    }
}

void Context2D::bezier_to(double c1x, double c1y, double c2x, double c2y, double x, double y)
{
    Matrix inv;
    if (!state_.m.invert(inv))
        return;
    if (path_.empty() || path_.back().pts.empty())
        move_to(c1x, c1y);
    double px, py;
    inv.apply(path_.back().pts.back().x, path_.back().pts.back().y, px, py);
    const int n = 24;
    for (int i = 1; i <= n; ++i)
    {
        const double t = static_cast<double>(i) / n, u = 1 - t;
        add_point(u * u * u * px + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x,
                  u * u * u * py + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y);
    }
}

void Context2D::arc_to(double x1, double y1, double x2, double y2, double r)
{
    Matrix inv;
    if (path_.empty() || path_.back().pts.empty() || !state_.m.invert(inv))
    {
        move_to(x1, y1);
        return;
    }
    double x0, y0;
    inv.apply(path_.back().pts.back().x, path_.back().pts.back().y, x0, y0);
    const double v1x = x0 - x1, v1y = y0 - y1, v2x = x2 - x1, v2y = y2 - y1;
    const double l1 = std::hypot(v1x, v1y), l2 = std::hypot(v2x, v2y);
    const double cross = v1x * v2y - v1y * v2x;
    if (r <= 0 || l1 == 0 || l2 == 0 || std::fabs(cross) < 1e-9)
    {
        line_to(x1, y1);
        return;
    }
    const double angle = std::acos(std::clamp((v1x * v2x + v1y * v2y) / (l1 * l2), -1.0, 1.0));
    const double dist = r / std::tan(angle / 2);
    const double t1x = x1 + v1x / l1 * dist, t1y = y1 + v1y / l1 * dist;
    const double t2x = x1 + v2x / l2 * dist, t2y = y1 + v2y / l2 * dist;
    // centre: from t1 along the normal towards the inside of the corner
    double nx = -v1y / l1, ny = v1x / l1;
    if (cross > 0)
        nx = -nx, ny = -ny;
    const double cx = t1x + nx * r, cy = t1y + ny * r;
    const double a0 = std::atan2(t1y - cy, t1x - cx), a1 = std::atan2(t2y - cy, t2x - cx);
    line_to(t1x, t1y);
    double sweep = a1 - a0;
    while (sweep > M_PI)
        sweep -= 2 * M_PI;
    while (sweep < -M_PI)
        sweep += 2 * M_PI;
    arc(cx, cy, r, a0, a0 + sweep, sweep < 0);
}

std::vector<Context2D::Polygon> Context2D::fill_polys() const
{
    std::vector<Polygon> out;
    for (const auto &sp : path_)
        if (sp.pts.size() >= 3)
            out.push_back(sp.pts);
    return out;
}

std::vector<Context2D::Polygon> Context2D::stroke_polys() const
{
    std::vector<Polygon> out;
    const double hw = std::max(state_.line_width, 0.0) * device_scale(state_.m) / 2;
    if (hw <= 0)
        return out;
    auto positive = [](Polygon &p) {
        double area = 0;
        for (std::size_t i = 0; i < p.size(); ++i)
        {
            const auto &a = p[i], &b = p[(i + 1) % p.size()];
            area += a.x * b.y - b.x * a.y;
        }
        if (area < 0)
            std::reverse(p.begin(), p.end());
    };
    auto disc = [&](const Point &c) {
        Polygon p;
        const int n = std::clamp(static_cast<int>(hw * 2), 8, 64);
        for (int i = 0; i < n; ++i)
            p.push_back({c.x + hw * std::cos(2 * M_PI * i / n), c.y + hw * std::sin(2 * M_PI * i / n)});
        positive(p);
        out.push_back(std::move(p));
    };
    for (const auto &sp : path_)
    {
        const auto &pts = sp.pts;
        if (pts.size() < 2)
            continue;
        const std::size_t segs = sp.closed ? pts.size() : pts.size() - 1;
        for (std::size_t i = 0; i < segs; ++i)
        {
            const Point &a = pts[i], &b = pts[(i + 1) % pts.size()];
            const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
            if (len < 1e-9)
                continue;
            const double nx = -dy / len * hw, ny = dx / len * hw;
            Polygon q{{a.x + nx, a.y + ny}, {b.x + nx, b.y + ny}, {b.x - nx, b.y - ny}, {a.x - nx, a.y - ny}};
            positive(q);
            out.push_back(std::move(q));
        }
        // joins (round): only where the direction changes noticeably and the line is wide enough to show it
        if (hw > 0.75)
        {
            const std::size_t first = sp.closed ? 0 : 1, last = sp.closed ? pts.size() : pts.size() - 1;
            for (std::size_t i = first; i < last; ++i)
                disc(pts[i]);
        }
    }
    return out;
}

// ---- rasteriser ------------------------------------------------------------------------------

void Context2D::fill_polygons(const std::vector<Polygon> &polys, bool evenodd, const Style *style, const Surface *image,
                              const Matrix *image_inverse, std::vector<std::uint8_t> *mask_out)
{
    Surface &s = *surface_;
    const int W = s.width(), H = s.height();
    if (W == 0 || H == 0)
        return;
    struct Edge
    {
        double x0, y0, x1, y1;
        int dir;
    };
    std::vector<Edge> edges;
    double miny = 1e300, maxy = -1e300, minx = 1e300, maxx = -1e300;
    for (const auto &p : polys)
        for (std::size_t i = 0; i < p.size(); ++i)
        {
            const Point &a = p[i], &b = p[(i + 1) % p.size()];
            if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y))
                return;
            minx = std::min({minx, a.x}), maxx = std::max({maxx, a.x});
            if (a.y == b.y)
                continue;
            if (a.y < b.y)
                edges.push_back({a.x, a.y, b.x, b.y, 1});
            else
                edges.push_back({b.x, b.y, a.x, a.y, -1});
            miny = std::min(miny, std::min(a.y, b.y));
            maxy = std::max(maxy, std::max(a.y, b.y));
        }
    if (edges.empty())
        return;
    const int y0 = std::max(0, static_cast<int>(std::floor(miny))), y1 = std::min(H, static_cast<int>(std::ceil(maxy)));
    const int bx0 = std::max(0, static_cast<int>(std::floor(minx))), bx1 = std::min(W, static_cast<int>(std::ceil(maxx)) + 1);
    if (y0 >= y1 || bx0 >= bx1)
        return;
    std::sort(edges.begin(), edges.end(), [](const Edge &l, const Edge &r) { return l.y0 < r.y0; });

    Paint paint;
    if (image)
    {
        paint.image = image;
        paint.inverse = *image_inverse;
        paint.smooth = state_.smoothing;
        paint.sx0 = image_rect_[0], paint.sy0 = image_rect_[1], paint.sx1 = image_rect_[2], paint.sy1 = image_rect_[3];
    }
    else if (style && style->gradient)
    {
        paint.gradient = style->gradient.get();
        paint.build_lut();
        style->gradient->transform.invert(paint.inverse);
    }
    else if (style && style->pattern)
    {
        paint.image = style->pattern.get();
        paint.repeat = true;
        state_.m.invert(paint.inverse);
        paint.sx1 = style->pattern->width(), paint.sy1 = style->pattern->height();
    }
    else if (style)
        paint.set_color(style->color);
    const Op op = op_from(state_.composite);
    const float alpha = static_cast<float>(std::clamp(state_.alpha, 0.0, 1.0));
    const std::uint8_t *clip = state_.clip && !mask_out ? state_.clip->data() : nullptr;

    std::vector<float> cov(static_cast<std::size_t>(W) + 2);
    std::vector<std::pair<double, int>> xs;
    std::vector<const Edge *> active;
    std::size_t next = 0;
    std::vector<std::uint8_t> mask;
    if (mask_out)
        mask.assign(static_cast<std::size_t>(W) * H, 0);
    for (int y = y0; y < y1; ++y)
    {
        while (next < edges.size() && edges[next].y0 < y + 1)
            active.push_back(&edges[next++]);
        active.erase(std::remove_if(active.begin(), active.end(), [&](const Edge *e) { return e->y1 <= y; }), active.end());
        std::fill(cov.begin() + bx0, cov.begin() + bx1 + 1, 0.f);
        int lo = W, hi = -1;
        for (int sub = 0; sub < 4; ++sub)
        {
            const double sy = y + (sub + 0.5) / 4;
            xs.clear();
            for (const Edge *e : active)
                if (sy >= e->y0 && sy < e->y1)
                    xs.push_back({e->x0 + (sy - e->y0) * (e->x1 - e->x0) / (e->y1 - e->y0), e->dir});
            std::sort(xs.begin(), xs.end());
            int wind = 0;
            for (std::size_t i = 0; i + 1 < xs.size(); ++i)
            {
                wind += xs[i].second;
                const bool inside = evenodd ? (wind & 1) != 0 : wind != 0;
                if (!inside)
                    continue;
                const double xa = std::clamp(xs[i].first, 0.0, static_cast<double>(W));
                const double xb = std::clamp(xs[i + 1].first, 0.0, static_cast<double>(W));
                if (xb <= xa)
                    continue;
                const int ia = static_cast<int>(xa), ib = static_cast<int>(xb);
                lo = std::min(lo, ia), hi = std::max(hi, std::min(ib, W - 1));
                if (ia == ib)
                    cov[ia] += static_cast<float>((xb - xa) * 0.25);
                else
                {
                    cov[ia] += static_cast<float>((ia + 1 - xa) * 0.25);
                    for (int i2 = ia + 1; i2 < ib; ++i2)
                        cov[i2] += 0.25f;
                    if (ib < W)
                        cov[ib] += static_cast<float>((xb - ib) * 0.25);
                }
            }
        }
        if (hi < lo)
            continue;
        std::uint8_t *row = s.data() + static_cast<std::size_t>(y) * W * 4;
        for (int x = lo; x <= hi; ++x)
        {
            float c = std::min(cov[x], 1.f);
            if (c <= 0.002f)
                continue;
            if (mask_out)
            {
                mask[static_cast<std::size_t>(y) * W + x] = static_cast<std::uint8_t>(c * 255 + 0.5f);
                continue;
            }
            if (clip)
                c *= clip[static_cast<std::size_t>(y) * W + x] / 255.f;
            c *= alpha;
            if (c <= 0.002f)
                continue;
            float src[4];
            paint.fetch(x, y, src);
            blend(row + x * 4, src, c, op);
            ++painted_;
        }
    }
    if (mask_out)
    {
        if (state_.clip)
            for (std::size_t i = 0; i < mask.size(); ++i)
                mask[i] = static_cast<std::uint8_t>(mask[i] * (*state_.clip)[i] / 255);
        *mask_out = std::move(mask);
    }
}

void Context2D::fill(bool evenodd) { fill_polygons(fill_polys(), evenodd, &state_.fill, nullptr, nullptr, nullptr); }

void Context2D::stroke() { fill_polygons(stroke_polys(), false, &state_.stroke, nullptr, nullptr, nullptr); }

void Context2D::clip(bool evenodd)
{
    auto mask = std::make_shared<std::vector<std::uint8_t>>();
    fill_polygons(fill_polys(), evenodd, nullptr, nullptr, nullptr, mask.get());
    if (mask->empty())
        mask->assign(static_cast<std::size_t>(surface_->width()) * surface_->height(), 0);
    state_.clip = mask;
}

void Context2D::fill_rect(double x, double y, double w, double h)
{
    auto saved = std::move(path_);
    path_.clear();
    rect(x, y, w, h);
    fill();
    path_ = std::move(saved);
}

void Context2D::stroke_rect(double x, double y, double w, double h)
{
    auto saved = std::move(path_);
    path_.clear();
    rect(x, y, w, h);
    stroke();
    path_ = std::move(saved);
}

void Context2D::clear_rect(double x, double y, double w, double h)
{
    // An untransformed clear of the whole canvas (the common case) is a memset.
    const Matrix &m = state_.m;
    if (m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.e == 0 && m.f == 0 && !state_.clip && x <= 0 && y <= 0 &&
        x + w >= surface_->width() && y + h >= surface_->height())
    {
        surface_->clear();
        return;
    }
    State saved = state_;
    state_.composite = "destination-out";
    state_.alpha = 1;
    state_.fill = Style{};
    state_.fill.color = {0, 0, 0, 1};
    fill_rect(x, y, w, h);
    state_ = std::move(saved);
}

void Context2D::draw_image(const Surface &image, double sx, double sy, double sw, double sh, double dx, double dy,
                           double dw, double dh)
{
    if (image.width() == 0 || image.height() == 0 || sw == 0 || sh == 0 || dw == 0 || dh == 0)
        return;
    if (sw < 0)
        sx += sw, sw = -sw;
    if (sh < 0)
        sy += sh, sh = -sh;
    // clip the source rectangle to the image and shrink the destination with it
    const double ox0 = std::max(sx, 0.0), oy0 = std::max(sy, 0.0);
    const double ox1 = std::min(sx + sw, static_cast<double>(image.width())), oy1 = std::min(sy + sh, static_cast<double>(image.height()));
    if (ox1 <= ox0 || oy1 <= oy0)
        return;
    const double kx = dw / sw, ky = dh / sh;
    dx += (ox0 - sx) * kx;
    dy += (oy0 - sy) * ky;
    dw = (ox1 - ox0) * kx;
    dh = (oy1 - oy0) * ky;
    sx = ox0, sy = oy0, sw = ox1 - ox0, sh = oy1 - oy0;
    // image space -> device: m * translate(dx,dy) * scale(dw/sw, dh/sh) * translate(-sx,-sy)
    const Matrix to_device = state_.m * Matrix{dw / sw, 0, 0, dh / sh, dx - sx * dw / sw, dy - sy * dh / sh};
    Matrix inv;
    if (!to_device.invert(inv))
        return;
    std::vector<Polygon> polys(1);
    const double corners[4][2] = {{sx, sy}, {sx + sw, sy}, {sx + sw, sy + sh}, {sx, sy + sh}};
    for (const auto &c : corners)
    {
        double px, py;
        to_device.apply(c[0], c[1], px, py);
        polys[0].push_back({px, py});
    }
    // Pixel-aligned unscaled blits sample exactly (no blur from the bilinear filter).
    const bool aligned = to_device.b == 0 && to_device.c == 0 && std::fabs(to_device.a - 1) < 1e-9 &&
                         std::fabs(to_device.d - 1) < 1e-9;
    const bool smooth = state_.smoothing;
    if (aligned)
        state_.smoothing = false;
    struct Guard
    {
        bool &flag;
        bool value;
        ~Guard() { flag = value; }
    } guard{state_.smoothing, smooth};
    image_rect_[0] = sx, image_rect_[1] = sy, image_rect_[2] = sx + sw, image_rect_[3] = sy + sh;
    fill_polygons(polys, false, nullptr, &image, &inv, nullptr);
}

void Context2D::fill_text(const std::string &text, double x, double y, bool stroke_it)
{
    (void)stroke_it; // strokeText is drawn filled with the stroke style
    const Style &style = stroke_it ? state_.stroke : state_.fill;
    const double px = state_.font_px;
    const double width = font_face_ ? font_face_->advance(text, px) : text.size() * px / 2;
    const std::string &al = state_.align;
    if (al == "center")
        x -= width / 2;
    else if (al == "right" || al == "end")
        x -= width;
    const double asc = font_face_ ? font_face_->ascent(px) : px * 0.8;
    const double desc = font_face_ ? font_face_->descent(px) : -px * 0.2;
    const std::string &bl = state_.baseline;
    if (bl == "top" || bl == "hanging")
        y += asc;
    else if (bl == "middle")
        y += (asc + desc) / 2;
    else if (bl == "bottom" || bl == "ideographic")
        y += desc;
    if (!font_face_ || !font_face_->loaded())
        return;
    const auto *info = fontinfo(*font_face_);
    const double ds = device_scale(state_.m);
    const float scale = stbtt_ScaleForMappingEmToPixels(info, static_cast<float>(px * ds));
    double penx, peny;
    state_.m.apply(x, y, penx, peny);
    Surface &s = *surface_;
    Paint paint;
    if (style.gradient)
    {
        paint.gradient = style.gradient.get();
        paint.build_lut();
        style.gradient->transform.invert(paint.inverse);
    }
    else
        paint.set_color(style.color);
    const Op op = op_from(state_.composite);
    const float alpha = static_cast<float>(std::clamp(state_.alpha, 0.0, 1.0));
    const auto cps = codepoints(text);
    for (std::size_t i = 0; i < cps.size(); ++i)
    {
        const int cp = cps[i];
        int w = 0, h = 0, xoff = 0, yoff = 0;
        const float frac = static_cast<float>(penx - std::floor(penx));
        unsigned char *bmp = stbtt_GetCodepointBitmapSubpixel(info, scale, scale, frac, 0, cp, &w, &h, &xoff, &yoff);
        const int ox = static_cast<int>(std::floor(penx)) + xoff, oy = static_cast<int>(std::lround(peny)) + yoff;
        for (int by = 0; bmp && by < h; ++by)
        {
            const int dy = oy + by;
            if (dy < 0 || dy >= s.height())
                continue;
            for (int bx = 0; bx < w; ++bx)
            {
                const int dx = ox + bx;
                if (dx < 0 || dx >= s.width() || !bmp[by * w + bx])
                    continue;
                float c = bmp[by * w + bx] / 255.f * alpha;
                if (state_.clip)
                    c *= (*state_.clip)[static_cast<std::size_t>(dy) * s.width() + dx] / 255.f;
                float src[4];
                paint.fetch(dx, dy, src);
                blend(s.data() + (static_cast<std::size_t>(dy) * s.width() + dx) * 4, src, c, op);
                ++painted_;
            }
        }
        if (bmp)
            stbtt_FreeBitmap(bmp, nullptr);
        int adv = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(info, cp, &adv, &lsb);
        double step = adv * scale;
        if (i + 1 < cps.size())
            step += stbtt_GetCodepointKernAdvance(info, cp, cps[i + 1]) * scale;
        // advance along the transformed x axis
        penx += step * state_.m.a / (ds ? ds : 1);
        peny += step * state_.m.b / (ds ? ds : 1);
    }
}

double Context2D::measure_text(const std::string &text) const
{
    return font_face_ ? font_face_->advance(text, state_.font_px) : text.size() * state_.font_px / 2;
}

std::vector<std::uint8_t> Context2D::get_image_data(int x, int y, int w, int h) const
{
    std::vector<std::uint8_t> out(static_cast<std::size_t>(std::max(w, 0)) * std::max(h, 0) * 4, 0);
    const Surface &s = *surface_;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
        {
            const int sx = x + i, sy = y + j;
            if (sx < 0 || sy < 0 || sx >= s.width() || sy >= s.height())
                continue;
            const std::uint8_t *p = s.data() + (static_cast<std::size_t>(sy) * s.width() + sx) * 4;
            std::uint8_t *o = out.data() + (static_cast<std::size_t>(j) * w + i) * 4;
            const int a = p[3];
            o[3] = static_cast<std::uint8_t>(a);
            for (int k = 0; k < 3; ++k)
                o[k] = a ? static_cast<std::uint8_t>(std::min(255, (p[k] * 255 + a / 2) / a)) : 0;
        }
    return out;
}

void Context2D::put_image_data(const std::uint8_t *rgba, int w, int h, int dx, int dy)
{
    Surface &s = *surface_;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
        {
            const int x = dx + i, y = dy + j;
            if (x < 0 || y < 0 || x >= s.width() || y >= s.height())
                continue;
            const std::uint8_t *p = rgba + (static_cast<std::size_t>(j) * w + i) * 4;
            std::uint8_t *o = s.data() + (static_cast<std::size_t>(y) * s.width() + x) * 4;
            for (int k = 0; k < 3; ++k)
                o[k] = static_cast<std::uint8_t>((p[k] * p[3] + 127) / 255);
            o[3] = p[3];
        }
}

} // namespace akeno::html5
