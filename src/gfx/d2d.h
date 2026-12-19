#pragma once
#include <d2d1_1.h>
#include <dwrite_2.h>
#include <wincodec.h>
#include <wrl/client.h>
#ifdef small
#undef small
#endif

#include <limits>
#include <memory>
#include <string>
#include <string_view>

#include "gfx/color.h"

namespace ly::gfx {

using Microsoft::WRL::ComPtr;

struct SizeF {
    float w = 0, h = 0;
};

struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    RectF inset(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    RectF inset(float l, float t, float rr, float bb) const { return {x + l, y + t, w - l - rr, h - t - bb}; }
    RectF moved(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
    D2D1_RECT_F d2d() const { return D2D1::RectF(x, y, x + w, y + h); }
    bool operator==(const RectF& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

enum class HAlign { Left, Center, Right };
enum class VAlign { Top, Middle, Bottom };

struct Font {
    std::wstring family = L"Segoe UI";
    float size = 13.33f;
    int weight = 400;
    bool italic = false;
    int stretch = 5;
    float tracking = 0;
    bool caps = false;
    bool operator==(const Font& o) const {
        return family == o.family && size == o.size && weight == o.weight && italic == o.italic && stretch == o.stretch &&
               tracking == o.tracking && caps == o.caps;
    }
};

float& corner_cap();

ID2D1Factory1* d2d();
IDWriteFactory2* dwrite();
IWICImagingFactory* wic();
IDWriteTextFormat* text_format(const Font& f);
bool has_font(const wchar_t* family);
std::wstring icon_family();

constexpr float kInf = std::numeric_limits<float>::infinity();

class TextLayout {
public:
    bool set(std::string_view text, const Font& font, float max_w, bool wrap, HAlign align = HAlign::Left,
             bool ellipsis = false);
    SizeF size() const { return size_; }
    IDWriteTextLayout* get() const { return layout_.Get(); }
    int hit_index(float x, float y) const;
    float caret_x(int index) const;

private:
    ComPtr<IDWriteTextLayout> layout_;
    std::string text_;
    std::wstring wtext_;
    Font font_;
    float max_w_ = -1;
    bool wrap_ = false, ellipsis_ = false;
    HAlign align_ = HAlign::Left;
    SizeF size_;
};

SizeF measure(std::string_view text, const Font& font, float max_w = kInf, bool wrap = false);

class Image;

class Canvas {
public:
    Canvas(ID2D1RenderTarget* rt, int gen);
    ID2D1RenderTarget* rt() const { return rt_; }
    int gen() const { return gen_; }

    void clear(Color c);
    void fill_rect(RectF r, Color c);
    void fill_rrect(RectF r, float radius, Color c);
    void stroke_rrect(RectF r, float radius, Color c, float width = 1.0f);
    void fill_ellipse(float cx, float cy, float rx, float ry, Color c);
    void stroke_ellipse(float cx, float cy, float rx, float ry, Color c, float width = 1.0f);
    void line(float x1, float y1, float x2, float y2, Color c, float width = 1.0f);
    void gradient_rrect(RectF r, float radius, Color c1, Color c2, bool diagonal = true);
    void vgradient_rect(RectF r, Color top, Color bottom);
    void hgradient_rrect(RectF r, float radius, Color left, Color right);
    void blob(float cx, float cy, float radius, Color c);
    void glow_rrect(RectF r, float radius, float cx, float cy, float glow_r, Color c);
    void arc(float cx, float cy, float radius, float start_deg, float sweep_deg, Color c, float width);
    void fill_svg(const char* d, float vb_w, float vb_h, RectF box, Color c);
    void stroke_svg(const char* d, float vb_w, float vb_h, RectF box, Color c, float width);

    void text(std::string_view s, const Font& f, RectF box, Color c, HAlign h = HAlign::Left,
              VAlign v = VAlign::Top, bool wrap = false, bool ellipsis = false);
    void layout(const TextLayout& tl, float x, float y, Color c);

    void image(const Image& img, RectF dst, float opacity = 1.0f, float radius = 0.0f);

    void push_clip(RectF r);
    void pop_clip();
    void push_layer(RectF r, float radius, float opacity = 1.0f);
    void push_band_layer(float cx, float half);
    void pop_layer();

    ID2D1SolidColorBrush* brush(Color c);

    void set_dirty(RectF r) {
        dirty_ = r;
        has_dirty_ = true;
    }
    bool visible(RectF r, float slack = 12) const;

private:
    ID2D1GradientStopCollection* stops(const D2D1_GRADIENT_STOP* st, int n);
    RectF dirty_;
    bool has_dirty_ = false;
    ID2D1RenderTarget* rt_;
    int gen_;
    ComPtr<ID2D1SolidColorBrush> brush_;
};

int new_target_gen();

}
