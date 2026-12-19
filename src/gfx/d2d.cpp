#include "gfx/d2d.h"

#include <atomic>
#include <cstdlib>
#include <cmath>
#include <map>
#include <mutex>
#include <unordered_map>
#include <tuple>

#include "core/text.h"
#include "gfx/icons.h"
#include "gfx/image.h"

namespace ly::gfx {

ID2D1Factory1* d2d() {
    static ComPtr<ID2D1Factory1> f;
    static std::once_flag once;
    std::call_once(once, [] {
        D2D1_FACTORY_OPTIONS opt{};
        D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory1), &opt,
                          reinterpret_cast<void**>(f.GetAddressOf()));
    });
    return f.Get();
}

IDWriteFactory2* dwrite() {
    static ComPtr<IDWriteFactory2> f;
    static std::once_flag once;
    std::call_once(once, [] {
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
                            reinterpret_cast<IUnknown**>(f.GetAddressOf()));
    });
    return f.Get();
}

IWICImagingFactory* wic() {
    static ComPtr<IWICImagingFactory> f;
    static std::once_flag once;
    std::call_once(once, [] {
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    });
    return f.Get();
}

int new_target_gen() {
    static std::atomic<int> g{0};
    return ++g;
}

bool has_font(const wchar_t* family) {
    ComPtr<IDWriteFontCollection> fc;
    if (FAILED(dwrite()->GetSystemFontCollection(&fc))) return false;
    UINT32 idx;
    BOOL exists = FALSE;
    fc->FindFamilyName(family, &idx, &exists);
    return exists != FALSE;
}

std::wstring icon_family() {
    static std::wstring fam = has_font(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    return fam;
}

IDWriteTextFormat* text_format(const Font& f) {
    static std::mutex m;
    static std::map<std::tuple<std::wstring, int, int, bool, int>, ComPtr<IDWriteTextFormat>> cache;
    std::lock_guard lk(m);
    auto key = std::make_tuple(f.family, static_cast<int>(std::lround(f.size * 100)), f.weight, f.italic, f.stretch);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second.Get();
    ComPtr<IDWriteTextFormat> tf;
    dwrite()->CreateTextFormat(f.family.c_str(), nullptr, static_cast<DWRITE_FONT_WEIGHT>(f.weight),
                               f.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, static_cast<DWRITE_FONT_STRETCH>(f.stretch),
                               f.size, L"en-us", &tf);
    return (cache[key] = tf).Get();
}

bool TextLayout::set(std::string_view text, const Font& font, float max_w, bool wrap, HAlign align, bool ellipsis) {
    if (layout_ && text == text_ && font == font_ && max_w == max_w_ && wrap == wrap_ && align == align_ &&
        ellipsis == ellipsis_)
        return false;
    text_ = std::string(text);
    wtext_ = widen(text);
    if (font.caps && !wtext_.empty()) CharUpperBuffW(wtext_.data(), static_cast<DWORD>(wtext_.size()));
    font_ = font;
    max_w_ = max_w;
    wrap_ = wrap;
    align_ = align;
    ellipsis_ = ellipsis;
    layout_.Reset();
    float w = std::isfinite(max_w) ? std::max(1.0f, max_w) : 100000.0f;
    dwrite()->CreateTextLayout(wtext_.c_str(), static_cast<UINT32>(wtext_.size()), text_format(font), w, 100000.0f,
                               &layout_);
    if (!layout_) {
        size_ = {};
        return true;
    }
    layout_->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (font.tracking != 0) {
        ComPtr<IDWriteTextLayout1> l1;
        if (SUCCEEDED(layout_.As(&l1)))
            l1->SetCharacterSpacing(0, font.tracking, 0, DWRITE_TEXT_RANGE{0, static_cast<UINT32>(wtext_.size())});
    }
    layout_->SetTextAlignment(align == HAlign::Center   ? DWRITE_TEXT_ALIGNMENT_CENTER
                              : align == HAlign::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                       : DWRITE_TEXT_ALIGNMENT_LEADING);
    if (ellipsis && std::isfinite(max_w)) {
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> sign;
        dwrite()->CreateEllipsisTrimmingSign(text_format(font), &sign);
        layout_->SetTrimming(&trim, sign.Get());
    }
    DWRITE_TEXT_METRICS tm{};
    layout_->GetMetrics(&tm);
    float width = tm.widthIncludingTrailingWhitespace;
    if (ellipsis && std::isfinite(max_w)) width = std::min(width, max_w);
    if (!std::isfinite(max_w) || align == HAlign::Left) {
        if (!std::isfinite(max_w)) layout_->SetMaxWidth(std::max(1.0f, std::ceil(width) + 1));
    }
    size_ = {std::ceil(width), std::ceil(tm.height)};
    if (wtext_.empty()) size_.h = std::ceil(tm.height > 0 ? tm.height : font.size * 1.33f);
    return true;
}

int TextLayout::hit_index(float x, float y) const {
    if (!layout_) return 0;
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    layout_->HitTestPoint(x, y, &trailing, &inside, &m);
    return static_cast<int>(m.textPosition + (trailing ? m.length : 0));
}

float TextLayout::caret_x(int index) const {
    if (!layout_) return 0;
    float px = 0, py = 0;
    DWRITE_HIT_TEST_METRICS m{};
    layout_->HitTestTextPosition(static_cast<UINT32>(std::max(0, index)), FALSE, &px, &py, &m);
    return px;
}

SizeF measure(std::string_view text, const Font& font, float max_w, bool wrap) {
    static std::mutex m;
    static std::map<std::tuple<std::string, std::wstring, int, int, int, bool>, SizeF> cache;
    auto key = std::make_tuple(std::string(text), font.family, static_cast<int>(font.size * 100), font.weight,
                               std::isfinite(max_w) ? static_cast<int>(max_w) : -1, wrap);
    {
        std::lock_guard lk(m);
        auto it = cache.find(key);
        if (it != cache.end()) return it->second;
    }
    TextLayout tl;
    tl.set(text, font, max_w, wrap);
    SizeF s = tl.size();
    std::lock_guard lk(m);
    if (cache.size() > 4000) cache.clear();
    cache[key] = s;
    return s;
}

static D2D1_COLOR_F dc(Color c) { return D2D1::ColorF(c.r, c.g, c.b, c.a); }

ID2D1GradientStopCollection* Canvas::stops(const D2D1_GRADIENT_STOP* st, int n) {
    struct Slot {
        int gen = -1;
        std::unordered_map<std::string, ComPtr<ID2D1GradientStopCollection>> map;
    };
    static Slot slots[4];
    static int next = 0;
    static std::mutex mu;
    std::lock_guard lk(mu);
    Slot* slot = nullptr;
    for (auto& sl : slots)
        if (sl.gen == gen_) slot = &sl;
    if (!slot) {
        slot = &slots[next];
        next = (next + 1) % 4;
        slot->gen = gen_;
        slot->map.clear();
    }
    if (slot->map.size() > 384) slot->map.clear();
    auto& cache = slot->map;
    std::string key(reinterpret_cast<const char*>(st), sizeof(D2D1_GRADIENT_STOP) * static_cast<size_t>(n));
    auto it = cache.find(key);
    if (it != cache.end()) return it->second.Get();
    ComPtr<ID2D1GradientStopCollection> col;
    rt_->CreateGradientStopCollection(st, static_cast<UINT32>(n), &col);
    return (cache[key] = col).Get();
}

bool Canvas::visible(RectF r, float slack) const {
    if (!has_dirty_) return true;
    D2D1_MATRIX_3X2_F m;
    rt_->GetTransform(&m);
    if (m._12 != 0 || m._21 != 0 || m._11 != 1 || m._22 != 1) return true;
    float x = r.x + m._31 - slack, y = r.y + m._32 - slack, x2 = r.r() + m._31 + slack, y2 = r.b() + m._32 + slack;
    return x < dirty_.r() && x2 > dirty_.x && y < dirty_.b() && y2 > dirty_.y;
}

Canvas::Canvas(ID2D1RenderTarget* rt, int gen) : rt_(rt), gen_(gen) {
    rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), &brush_);
}

ID2D1SolidColorBrush* Canvas::brush(Color c) {
    brush_->SetColor(dc(c));
    return brush_.Get();
}

void Canvas::clear(Color c) { rt_->Clear(dc(c)); }

void Canvas::fill_rect(RectF r, Color c) {
    if (r.w <= 0 || r.h <= 0) return;
    rt_->FillRectangle(r.d2d(), brush(c));
}

float& corner_cap() {
    static float v = kInf;
    return v;
}

static float cap_r(RectF r, float radius) {
    if (radius <= 0) return radius;
    float m = std::min(r.w, r.h);
    if (std::fabs(r.w - r.h) < 1.5f && radius >= m / 2 - 1) return radius;
    return std::min(radius, corner_cap());
}

void Canvas::fill_rrect(RectF r, float radius, Color c) {
    radius = cap_r(r, radius);
    if (r.w <= 0 || r.h <= 0) return;
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius <= 0.01f) return fill_rect(r, c);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), brush(c));
}

void Canvas::stroke_rrect(RectF r, float radius, Color c, float width) {
    radius = cap_r(r, radius);
    if (r.w <= 0 || r.h <= 0) return;
    RectF in = r.inset(width / 2);
    radius = std::max(0.0f, std::min({radius - width / 2, in.w / 2, in.h / 2}));
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(in.d2d(), radius, radius), brush(c), width);
}

void Canvas::fill_ellipse(float cx, float cy, float rx, float ry, Color c) {
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush(c));
}

void Canvas::stroke_ellipse(float cx, float cy, float rx, float ry, Color c, float width) {
    rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rx, ry), brush(c), width);
}

void Canvas::line(float x1, float y1, float x2, float y2, Color c, float width) {
    rt_->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush(c), width);
}

void Canvas::gradient_rrect(RectF r, float radius, Color c1, Color c2, bool diagonal) {
    radius = cap_r(r, radius);
    if (r.w <= 0 || r.h <= 0) return;
    D2D1_GRADIENT_STOP stops[2] = {{0.0f, dc(c1)}, {1.0f, dc(c2)}};
    ID2D1GradientStopCollection* col = this->stops(stops, 2);
    ComPtr<ID2D1LinearGradientBrush> b;
    D2D1_POINT_2F p0 = D2D1::Point2F(r.x, r.y);
    D2D1_POINT_2F p1 = diagonal ? D2D1::Point2F(r.r(), r.b()) : D2D1::Point2F(r.x, r.b());
    rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(p0, p1), col, &b);
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius > 0.01f) rt_->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), b.Get());
    else rt_->FillRectangle(r.d2d(), b.Get());
}

void Canvas::vgradient_rect(RectF r, Color top, Color bottom) { gradient_rrect(r, 0, top, bottom, false); }

void Canvas::hgradient_rrect(RectF r, float radius, Color left, Color right) {
    radius = cap_r(r, radius);
    if (r.w <= 0 || r.h <= 0) return;
    D2D1_GRADIENT_STOP stops[2] = {{0.0f, dc(left)}, {1.0f, dc(right)}};
    ID2D1GradientStopCollection* col = this->stops(stops, 2);
    ComPtr<ID2D1LinearGradientBrush> b;
    rt_->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.x, r.y), D2D1::Point2F(r.r(), r.y)), col, &b);
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius > 0.01f) rt_->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), b.Get());
    else rt_->FillRectangle(r.d2d(), b.Get());
}

void Canvas::blob(float cx, float cy, float radius, Color c) {
    if (radius <= 0) return;
    D2D1_GRADIENT_STOP stops[3] = {{0.0f, dc(c)}, {0.45f, dc(c.with_alpha(c.a * 0.55f))}, {1.0f, dc(c.with_alpha(0))}};
    ID2D1GradientStopCollection* col = this->stops(stops, 3);
    ComPtr<ID2D1RadialGradientBrush> b;
    rt_->CreateRadialGradientBrush(
        D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), radius, radius), col, &b);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), b.Get());
}

void Canvas::glow_rrect(RectF r, float radius, float cx, float cy, float glow_r, Color c) {
    radius = cap_r(r, radius);
    if (r.w <= 0 || r.h <= 0 || glow_r <= 0) return;
    D2D1_GRADIENT_STOP st[3] = {{0.0f, dc(c)}, {0.45f, dc(c.with_alpha(c.a * 0.55f))}, {1.0f, dc(c.with_alpha(0))}};
    ID2D1GradientStopCollection* col = stops(st, 3);
    ComPtr<ID2D1RadialGradientBrush> b;
    rt_->CreateRadialGradientBrush(
        D2D1::RadialGradientBrushProperties(D2D1::Point2F(cx, cy), D2D1::Point2F(0, 0), glow_r, glow_r), col, &b);
    radius = std::min({radius, r.w / 2, r.h / 2});
    if (radius > 0.01f) rt_->FillRoundedRectangle(D2D1::RoundedRect(r.d2d(), radius, radius), b.Get());
    else rt_->FillRectangle(r.d2d(), b.Get());
}

void Canvas::arc(float cx, float cy, float radius, float start_deg, float sweep_deg, Color c, float width) {
    if (sweep_deg <= 0.01f) return;
    if (sweep_deg >= 359.99f) return stroke_ellipse(cx, cy, radius, radius, c, width);
    ComPtr<ID2D1PathGeometry> g;
    d2d()->CreatePathGeometry(&g);
    ComPtr<ID2D1GeometrySink> sink;
    g->Open(&sink);
    auto pt = [&](float deg) {
        float a = (deg - 90.0f) * 3.14159265f / 180.0f;
        return D2D1::Point2F(cx + radius * std::cos(a), cy + radius * std::sin(a));
    };
    sink->BeginFigure(pt(start_deg), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc(D2D1::ArcSegment(pt(start_deg + sweep_deg), D2D1::SizeF(radius, radius), 0,
                                  D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                  sweep_deg > 180 ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    ComPtr<ID2D1StrokeStyle> ss;
    d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND), nullptr, 0, &ss);
    rt_->DrawGeometry(g.Get(), brush(c), width, ss.Get());
}

static ComPtr<ID2D1PathGeometry> svg_geometry(const char* d, bool lines = false) {
    ComPtr<ID2D1PathGeometry> g;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(d2d()->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return nullptr;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    const char* p = d;
    auto skip = [&] {
        while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t') ++p;
    };
    auto num = [&]() -> float {
        skip();
        char* end = nullptr;
        float v = std::strtof(p, &end);
        p = end;
        return v;
    };
    auto flag = [&]() -> bool {
        skip();
        bool f = *p == '1';
        ++p;
        return f;
    };
    auto has_num = [&] {
        skip();
        return *p == '-' || *p == '.' || (*p >= '0' && *p <= '9');
    };
    float cx = 0, cy = 0, sx = 0, sy = 0, c2x = 0, c2y = 0;
    bool open = false;
    char cmd = 0, last = 0;
    while (true) {
        skip();
        if (!*p) break;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) cmd = *p++;
        bool rel = cmd >= 'a';
        char C = static_cast<char>(rel ? cmd - 32 : cmd);
        float ox = rel ? cx : 0, oy = rel ? cy : 0;
        switch (C) {
        case 'M': {
            if (open) sink->EndFigure(lines ? D2D1_FIGURE_END_OPEN : D2D1_FIGURE_END_CLOSED);
            cx = ox + num();
            cy = oy + num();
            sx = cx;
            sy = cy;
            sink->BeginFigure(D2D1::Point2F(cx, cy), lines ? D2D1_FIGURE_BEGIN_HOLLOW : D2D1_FIGURE_BEGIN_FILLED);
            open = true;
            cmd = rel ? 'l' : 'L';
            break;
        }
        case 'L': cx = ox + num(); cy = oy + num(); sink->AddLine(D2D1::Point2F(cx, cy)); break;
        case 'H': cx = ox + num(); sink->AddLine(D2D1::Point2F(cx, cy)); break;
        case 'V': cy = (rel ? cy : 0) + num(); sink->AddLine(D2D1::Point2F(cx, cy)); break;
        case 'C': {
            float x1 = ox + num(), y1 = oy + num(), x2 = ox + num(), y2 = oy + num(), x = ox + num(), y = oy + num();
            sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), D2D1::Point2F(x, y)));
            c2x = x2; c2y = y2; cx = x; cy = y;
            break;
        }
        case 'S': {
            float x1 = cx, y1 = cy;
            if (last == 'C' || last == 'S') { x1 = 2 * cx - c2x; y1 = 2 * cy - c2y; }
            float x2 = ox + num(), y2 = oy + num(), x = ox + num(), y = oy + num();
            sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), D2D1::Point2F(x, y)));
            c2x = x2; c2y = y2; cx = x; cy = y;
            break;
        }
        case 'A': {
            float rx = num(), ry = num(), rot = num();
            bool large = flag(), sweep = flag();
            float x = ox + num(), y = oy + num();
            sink->AddArc(D2D1::ArcSegment(D2D1::Point2F(x, y), D2D1::SizeF(rx, ry), rot,
                                          sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                          large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            cx = x; cy = y;
            break;
        }
        case 'Z':
            if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            open = false;
            cx = sx;
            cy = sy;
            break;
        default: ++p; break;
        }
        last = C;
        if (C == 'Z') continue;
        if (!has_num() && *p && !((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))) ++p;
    }
    if (open) sink->EndFigure(lines ? D2D1_FIGURE_END_OPEN : D2D1_FIGURE_END_CLOSED);
    sink->Close();
    return g;
}

void Canvas::fill_svg(const char* d, float vb_w, float vb_h, RectF box, Color c) {
    static std::unordered_map<const char*, ComPtr<ID2D1PathGeometry>> cache;
    auto& g = cache[d];
    if (!g) g = svg_geometry(d);
    if (!g) return;
    float k = std::min(box.w / vb_w, box.h / vb_h);
    float x = box.x + (box.w - vb_w * k) / 2, y = box.y + (box.h - vb_h * k) / 2;
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * old);
    rt_->FillGeometry(g.Get(), brush(c));
    rt_->SetTransform(old);
}

void Canvas::stroke_svg(const char* d, float vb_w, float vb_h, RectF box, Color c, float width) {
    static std::unordered_map<const char*, ComPtr<ID2D1PathGeometry>> cache;
    static ComPtr<ID2D1StrokeStyle> round;
    if (!round)
        d2d()->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                             D2D1_LINE_JOIN_ROUND),
                                 nullptr, 0, &round);
    auto& g = cache[d];
    if (!g) g = svg_geometry(d, true);
    if (!g) return;
    float k = std::min(box.w / vb_w, box.h / vb_h);
    float x = box.x + (box.w - vb_w * k) / 2, y = box.y + (box.h - vb_h * k) / 2;
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * old);
    rt_->DrawGeometry(g.Get(), brush(c), width, round.Get());
    rt_->SetTransform(old);
}

static const char* icon_path(std::string_view s, const Font& f) {
    if (s.size() != 3 || static_cast<unsigned char>(s[0]) != 0xEE) {
        if (s.size() != 3 || static_cast<unsigned char>(s[0]) != 0xEF) return nullptr;
    }
    if (f.family != icon_family()) return nullptr;
    uint32_t cp = ((static_cast<unsigned char>(s[0]) & 0x0F) << 12) | ((static_cast<unsigned char>(s[1]) & 0x3F) << 6) |
                  (static_cast<unsigned char>(s[2]) & 0x3F);
    return line_icon(cp);
}

void Canvas::text(std::string_view s, const Font& f, RectF box, Color c, HAlign h, VAlign v, bool wrap, bool ellipsis) {
    if (s.empty()) return;
    TextLayout tl;
    tl.set(s, f, box.w > 0 ? box.w : kInf, wrap, h, ellipsis);
    SizeF sz = tl.size();
    float x = box.x, y = box.y;
    if (box.w <= 0) {
        if (h == HAlign::Center) x -= sz.w / 2;
        else if (h == HAlign::Right) x -= sz.w;
    }
    if (v == VAlign::Middle) y = box.y + (box.h - sz.h) / 2;
    else if (v == VAlign::Bottom) y = box.b() - sz.h;
    if (const char* d = icon_path(s, f)) {
        float em = f.size * 1.08f;
        float gx = box.w > 0 ? (h == HAlign::Center ? box.x + (box.w - em) / 2 : h == HAlign::Right ? box.r() - em : box.x)
                             : x + (sz.w - em) / 2;
        float gy = y + (sz.h - em) / 2;
        float w = std::max(1.75f, 1.35f * 24.0f / em);
        stroke_svg(d, 24, 24, {gx, gy, em, em}, c, w);
        return;
    }
    layout(tl, x, y, c);
}

void Canvas::layout(const TextLayout& tl, float x, float y, Color c) {
    if (!tl.get()) return;
    rt_->DrawTextLayout(D2D1::Point2F(x, y), tl.get(), brush(c), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

void Canvas::image(const Image& img, RectF dst, float opacity, float radius) {
    ID2D1Bitmap* bmp = img.device_bitmap(rt_, gen_);
    if (!bmp || dst.w <= 0 || dst.h <= 0) return;
    if (radius <= 0.01f) {
        rt_->DrawBitmap(bmp, dst.d2d(), opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        return;
    }
    push_layer(dst, radius, opacity);
    rt_->DrawBitmap(bmp, dst.d2d(), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    pop_layer();
}

void Canvas::push_clip(RectF r) { rt_->PushAxisAlignedClip(r.d2d(), D2D1_ANTIALIAS_MODE_ALIASED); }
void Canvas::pop_clip() { rt_->PopAxisAlignedClip(); }

void Canvas::push_layer(RectF r, float radius, float opacity) {
    radius = cap_r(r, radius);
    ComPtr<ID2D1RoundedRectangleGeometry> g;
    radius = std::min({radius, r.w / 2, r.h / 2});
    d2d()->CreateRoundedRectangleGeometry(D2D1::RoundedRect(r.d2d(), radius, radius), &g);
    rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), g.Get(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                         D2D1::IdentityMatrix(), opacity),
                   nullptr);
}
void Canvas::push_band_layer(float cx, float half) {
    half = std::max(half, 1.0f);
    D2D1_GRADIENT_STOP st[3] = {{0.0f, D2D1::ColorF(1, 1, 1, 0)}, {0.5f, D2D1::ColorF(1, 1, 1, 1)}, {1.0f, D2D1::ColorF(1, 1, 1, 0)}};
    ComPtr<ID2D1LinearGradientBrush> b;
    rt_->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(cx - half, 0), D2D1::Point2F(cx + half, 0)),
                                   stops(st, 3), &b);
    rt_->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                         D2D1::IdentityMatrix(), 1.0f, b.Get()),
                   nullptr);
}

void Canvas::pop_layer() { rt_->PopLayer(); }

}
