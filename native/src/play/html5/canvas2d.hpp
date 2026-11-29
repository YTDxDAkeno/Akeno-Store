// Akeno Gaming Hub - HTML5 runtime: a software CanvasRenderingContext2D.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pixels are premultiplied RGBA bytes (R at the lowest address). Paths are flattened to polygons
// in device space and filled with 4x vertical / exact horizontal coverage (anti-aliased);
// strokes become one same-oriented polygon per segment plus round joins, unioned by the
// non-zero rule. drawImage fills the destination rectangle with an image paint through the
// inverse transform, so rotation and scaling need no separate path. No SDL, no JS here: the
// tests drive it directly.
#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace akeno::html5
{

struct Color
{
    float r = 0, g = 0, b = 0, a = 1; // straight alpha, 0..1
};
// CSS colours: #rgb #rgba #rrggbb #rrggbbaa, rgb()/rgba() (numbers or percent), hsl()/hsla(),
// "transparent" and the CSS named colours games use. False for anything else.
bool parse_color(const std::string &text, Color &out);
std::string color_string(const Color &c); // what fillStyle reads back: "#rrggbb" or "rgba(...)"

struct Matrix
{
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0; // x' = a*x + c*y + e, y' = b*x + d*y + f
    Matrix operator*(const Matrix &m) const;         // this then... (this * m): apply m first
    void apply(double x, double y, double &ox, double &oy) const;
    bool invert(Matrix &out) const;
};

class Surface
{
  public:
    Surface(int w, int h) { resize(w, h); }
    void resize(int w, int h);
    int width() const { return w_; }
    int height() const { return h_; }
    std::uint8_t *data() { return px_.data(); }
    const std::uint8_t *data() const { return px_.data(); }
    void clear() { std::fill(px_.begin(), px_.end(), 0); }

  private:
    int w_ = 0, h_ = 0;
    std::vector<std::uint8_t> px_;
};

struct GradientStop
{
    double offset;
    Color color;
};
struct Gradient
{
    bool radial = false;
    double x0 = 0, y0 = 0, r0 = 0, x1 = 0, y1 = 0, r1 = 0;
    std::vector<GradientStop> stops;
    Matrix transform; // user space at the time of use is applied when painting
};

// A fill or stroke style: a colour, a gradient or an image pattern.
struct Style
{
    Color color;
    std::shared_ptr<Gradient> gradient;
    std::shared_ptr<Surface> pattern; // repeated image
};

class Font
{
  public:
    // A TrueType file (the hub's Inter). False if it cannot be read.
    bool load(const std::string &path);
    bool loaded() const { return !data_.empty(); }
    double advance(const std::string &utf8, double px) const;
    double ascent(double px) const;
    double descent(double px) const;
    const void *info() const { return info_.get(); }

  private:
    std::vector<unsigned char> data_;
    std::shared_ptr<void> info_;
};

class Context2D
{
  public:
    explicit Context2D(std::shared_ptr<Surface> surface) : surface_(std::move(surface)) { reset(); }
    Surface &surface() { return *surface_; }
    std::shared_ptr<Surface> surface_ptr() { return surface_; }
    void reset(); // state after canvas.width = ... (also clears the pixels)
    void set_font_face(const Font *font) { font_face_ = font; }

    // state
    void save();
    void restore();
    void set_transform(const Matrix &m) { state_.m = m; }
    void transform(const Matrix &m) { state_.m = state_.m * m; }
    const Matrix &matrix() const { return state_.m; }
    void translate(double x, double y);
    void scale(double x, double y);
    void rotate(double angle);

    struct State
    {
        Matrix m;
        Style fill, stroke;
        double alpha = 1, line_width = 1, font_px = 10;
        std::string font = "10px sans-serif";
        std::string align = "start", baseline = "alphabetic";
        std::string composite = "source-over";
        bool smoothing = true;
        std::shared_ptr<std::vector<std::uint8_t>> clip; // coverage mask, nullptr = none
    };
    State &state() { return state_; }
    void set_font(const std::string &css); // "bold 16px Arial" -> px

    // paths
    void begin_path();
    void move_to(double x, double y);
    void line_to(double x, double y);
    void close_path();
    void rect(double x, double y, double w, double h);
    void arc(double x, double y, double r, double a0, double a1, bool ccw);
    void ellipse(double x, double y, double rx, double ry, double rot, double a0, double a1, bool ccw);
    void quadratic_to(double cx, double cy, double x, double y);
    void bezier_to(double c1x, double c1y, double c2x, double c2y, double x, double y);
    void arc_to(double x1, double y1, double x2, double y2, double r);
    void fill(bool evenodd = false);
    void stroke();
    void clip(bool evenodd = false);

    // drawing
    void fill_rect(double x, double y, double w, double h);
    void stroke_rect(double x, double y, double w, double h);
    void clear_rect(double x, double y, double w, double h);
    // Source rectangle (sx, sy, sw, sh) of `image` into (dx, dy, dw, dh).
    void draw_image(const Surface &image, double sx, double sy, double sw, double sh, double dx, double dy, double dw,
                    double dh);
    void fill_text(const std::string &text, double x, double y, bool stroke_it = false);
    double measure_text(const std::string &text) const;

    // straight-alpha RGBA, as ImageData holds it
    std::vector<std::uint8_t> get_image_data(int x, int y, int w, int h) const;
    void put_image_data(const std::uint8_t *rgba, int w, int h, int dx, int dy);

    std::uint64_t pixels_painted() const { return painted_; }

  private:
    struct Point
    {
        double x, y;
    };
    struct SubPath
    {
        std::vector<Point> pts; // device space
        bool closed = false;
    };
    using Polygon = std::vector<Point>;
    // coverage per pixel row, then composite with `paint`
    void fill_polygons(const std::vector<Polygon> &polys, bool evenodd, const Style *style, const Surface *image,
                       const Matrix *image_inverse, std::vector<std::uint8_t> *mask_out);
    void add_point(double x, double y); // user space
    std::vector<Polygon> fill_polys() const;
    std::vector<Polygon> stroke_polys() const;

    std::shared_ptr<Surface> surface_;
    State state_;
    std::vector<State> stack_;
    std::vector<SubPath> path_;
    const Font *font_face_ = nullptr;
    std::uint64_t painted_ = 0;
    double image_rect_[4] = {0, 0, 0, 0}; // drawImage source rectangle for fill_polygons
};

} // namespace akeno::html5
