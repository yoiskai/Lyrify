#include "ui/theme.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace ly::ui {

static Theme g_theme;

Theme& T() { return g_theme; }

const std::vector<Accent>& accents() {
    static const std::vector<Accent> a = {
        {"mono", nullptr, nullptr, nullptr},
        {"violet", "#8b5cf6", "#a78bfa", "#ffffff"},
        {"blue", "#3b82f6", "#60a5fa", "#ffffff"},
        {"green", "#22c55e", "#4ade80", "#000000"},
        {"pink", "#ec4899", "#f472b6", "#ffffff"},
        {"orange", "#f97316", "#fb923c", "#000000"},
    };
    return a;
}

bool is_custom_accent(const std::string& name) {
    if (name.size() != 7 || name[0] != '#') return false;
    for (size_t i = 1; i < 7; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(name[i]))) return false;
    return true;
}

Color accent_swatch(const std::string& name) {
    for (auto& a : accents())
        if (name == a.name && a.color) return Color::hex(a.color);
    if (is_custom_accent(name)) return Color::hex(name);
    return g_theme.dark ? Color::hex("#ffffff") : Color::hex("#0a0a0a");
}

Theme make_theme(bool dark, const std::string& accent_name) {
    Theme t;
    auto h = Color::hex;
    if (dark) {
        t.bg = h("#0a0a0a"); t.side = h("#111111"); t.card = h("#161616"); t.card2 = h("#1d1d1d");
        t.line = h("#242424"); t.text = h("#ededed"); t.muted = h("#8b8b8b"); t.faint = h("#5c5c5c");
        t.field = h("#0e0e0e"); t.off = h("#2c2c2c"); t.knob_off = h("#a3a3a3"); t.hover = h("#161616");
        t.sel = h("#1f1f1f"); t.seg = h("#262626"); t.seg_line = h("#333333"); t.toast = h("#1a1a1a");
        t.toast_fg = h("#ededed");
    } else {
        t.bg = h("#f3f3f4"); t.side = h("#ffffff"); t.card = h("#fafafa"); t.card2 = h("#f0f0f1");
        t.line = h("#e4e4e7"); t.text = h("#111113"); t.muted = h("#6b6b73"); t.faint = h("#a1a1aa");
        t.field = h("#ffffff"); t.off = h("#d4d4d8"); t.knob_off = h("#ffffff"); t.hover = h("#ebebed");
        t.sel = h("#e6e6e9"); t.seg = h("#ffffff"); t.seg_line = h("#d4d4d8"); t.toast = h("#1a1a1a");
        t.toast_fg = h("#f2f2f3");
    }
    if (bg_tint().a > 0) {
        Color tint = bg_tint().with_alpha(1);
        t.bg = dark ? tint : mix(t.bg, tint, 0.22);
    }
    t.dark = dark;
    t.accent_name = "mono";
    const Accent* acc = nullptr;
    for (auto& a : accents())
        if (accent_name == a.name) acc = &a;
    if (acc && acc->color) {
        t.accent_name = acc->name;
        t.accent = h(acc->color);
        t.accent_hi = h(acc->hover);
        t.on_accent = h(acc->on);
    } else if (is_custom_accent(accent_name)) {
        Color c = h(accent_name);
        t.accent_name = accent_name;
        t.accent = c;
        t.accent_hi = mix(c, h("#ffffff"), 0.22);
        double lum = 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b;
        t.on_accent = lum > 0.55 ? h("#111113") : h("#ffffff");
    } else if (dark) {
        t.accent = h("#f2f2f3");
        t.accent_hi = h("#ffffff");
        t.on_accent = h("#111113");
    } else {
        t.accent = h("#1d1d20");
        t.accent_hi = h("#3a3a40");
        t.on_accent = h("#ffffff");
    }
    return t;
}

void compute_theme(bool dark, const std::string& accent_name) { g_theme = make_theme(dark, accent_name); }

void set_theme(const Theme& t) { g_theme = t; }

Theme blend_theme(const Theme& a, const Theme& b, double k) {
    Theme t = k < 0.5 ? a : b;
    Color Theme::*roles[] = {&Theme::bg, &Theme::side, &Theme::card, &Theme::card2, &Theme::line, &Theme::text,
                             &Theme::muted, &Theme::faint, &Theme::field, &Theme::off, &Theme::knob_off,
                             &Theme::hover, &Theme::sel, &Theme::seg, &Theme::seg_line, &Theme::toast,
                             &Theme::toast_fg, &Theme::accent, &Theme::accent_hi, &Theme::on_accent};
    for (auto r : roles) t.*r = mix(a.*r, b.*r, k);
    return t;
}

bool system_dark() {
    DWORD v = 1, size = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS)
        return true;
    return v == 0;
}

gfx::Font with_size(gfx::Font f, float points) {
    f.size = pt(points);
    return f;
}

const Fonts& F() {
    static Fonts f = [] {
        Fonts x;
        auto reg = [](float p) { return gfx::Font{L"Segoe UI", pt(p), 400}; };
        auto semi = [](float p) { return gfx::Font{L"Segoe UI", pt(p), 600}; };
        auto icon = [](float p) { return gfx::Font{gfx::icon_family(), pt(p), 400}; };
        bool bahn = gfx::has_font(L"Bahnschrift");
        auto head = [bahn](float p, int w, bool caps, float track) {
            gfx::Font f{bahn ? L"Bahnschrift" : L"Segoe UI", pt(p), w};
            f.stretch = bahn ? 4 : 5;
            f.caps = caps;
            f.tracking = track;
            return f;
        };
        x.h1 = head(19, 600, true, 0.8f);
        x.h2 = semi(16);
        x.brand = head(13.5f, 700, true, 2.2f);
        x.nav = reg(10.5f);
        x.body = reg(10);
        x.bodyb = semi(10);
        x.small = reg(9);
        x.tiny = head(8.5f, 600, true, 1.1f);
        x.lyric = semi(17);
        x.lyric_l = semi(14);
        x.stat = head(19, 600, false, 0.2f);
        x.hero = head(44, 400, false, 0);
        x.btn = semi(10);
        x.icon = icon(12);
        x.icon_s = icon(11);
        x.icon_xs = icon(9);
        x.icon_l = icon(30);
        x.emoji = gfx::Font{L"Segoe UI Emoji", pt(12), 400};
        return x;
    }();
    return f;
}

void paint_glass(gfx::Canvas& c, gfx::RectF r, float radius, Glass kind, float boost, float op) {
    if (r.w <= 0 || r.h <= 0) return;
    radius = std::min({radius, r.w / 2, r.h / 2});
    float see = glass_see_through();
    auto a = [&](Color col, float k = 1) { return col.with_alpha(std::clamp(col.a * op * k, 0.0f, 1.0f)); };
    const Theme& t = g_theme;
    float b = std::clamp(boost, 0.0f, 1.0f);
    switch (kind) {
    case Glass::Panel:
        c.fill_rrect(r, radius, a(t.side, 1 - (1 - glass_alpha()) * see * 0.8f));
        c.stroke_rrect(r.inset(0.5f), radius - 0.5f, a(t.line), 1);
        break;
    case Glass::Card:
        c.fill_rrect(r, radius, a(mix(t.card, t.card2, b)));
        c.stroke_rrect(r.inset(0.5f), radius - 0.5f, a(t.line), 1);
        break;
    case Glass::Raised:
        c.fill_rrect(r, radius, a(mix(t.sel, t.card2, b * 0.5f)));
        c.stroke_rrect(r.inset(0.5f), radius - 0.5f, a(mix(t.line, t.seg_line, b)), 1);
        break;
    case Glass::Content: {
        Color base = mix(t.card, t.card2, b);
        if (card_tint().a > 0) base = mix(base, card_tint().with_alpha(1), t.dark ? 0.32f : 0.22f);
        float k = card_alpha();
        if (k > 0.01f) c.fill_rrect(r, radius, a(base, k));
        c.stroke_rrect(r.inset(0.5f), radius - 0.5f, a(mix(t.line, t.text, (1 - k) * 0.07f)), 1);
        break;
    }
    case Glass::Inset:
        c.fill_rrect(r, radius, a(t.field));
        c.stroke_rrect(r.inset(0.5f), radius - 0.5f, a(mix(t.line, t.seg_line, 0.4f + 0.6f * b)), 1);
        break;
    }
}

gfx::RectF snap_px(gfx::Canvas& c, gfx::RectF r) {
    D2D1_MATRIX_3X2_F m;
    c.rt()->GetTransform(&m);
    if (m._11 != 1 || m._22 != 1 || m._12 != 0 || m._21 != 0) return r;
    float dx = 96, dy = 96;
    c.rt()->GetDpi(&dx, &dy);
    float k = dx / 96;
    auto sx = [&](float v) { return std::round((v + m._31) * k) / k - m._31; };
    auto sy = [&](float v) { return std::round((v + m._32) * k) / k - m._32; };
    float x = sx(r.x), y = sy(r.y);
    return {x, y, sx(r.r()) - x, sy(r.b()) - y};
}

void paint_brackets(gfx::Canvas& c, gfx::RectF r, Color col, float pad, float len, float w) {
    if (col.a <= 0.01f) return;
    gfx::RectF o{r.x - pad, r.y - pad, r.w + 2 * pad, r.h + 2 * pad};
    len = std::min({len, o.w / 2, o.h / 2});
    if (w <= 2) {
        float dx = 96, dy = 96;
        c.rt()->GetDpi(&dx, &dy);
        float k = dx / 96;
        w = std::max(1.0f, std::round(w * k)) / k;
    }
    auto corner = [&](float x, float y, float dx, float dy) {
        c.fill_rect({dx > 0 ? x : x - len, dy > 0 ? y : y - w, len, w}, col);
        c.fill_rect({dx > 0 ? x : x - w, dy > 0 ? y + w : y - len, w, len - w}, col);
    };
    corner(o.x, o.y, 1, 1);
    corner(o.r(), o.y, -1, 1);
    corner(o.x, o.b(), 1, -1);
    corner(o.r(), o.b(), -1, -1);
}

Color bracket_color() {
    const Theme& t = g_theme;
    return t.accent_name == "mono" ? t.text : t.accent;
}

float& glass_see_through() {
    static float v = 0;
    return v;
}

float& glass_alpha() {
    static float v = 0.64f;
    return v;
}

Color& card_tint() {
    static Color c{0, 0, 0, 0};
    return c;
}

float& card_alpha() {
    static float v = 1;
    return v;
}

Color& bg_tint() {
    static Color c{0, 0, 0, 0};
    return c;
}

void paint_backdrop(gfx::Canvas& c, gfx::RectF r) {
    float see = glass_see_through();
    c.fill_rect(r, g_theme.bg.with_alpha(1.0f - (1.0f - glass_alpha()) * see));
}

const std::vector<Color> VIVID = {Color::hex("#a855f7"), Color::hex("#3b82f6"), Color::hex("#22c55e"),
                                  Color::hex("#f59e0b"), Color::hex("#ec4899"), Color::hex("#06b6d4"),
                                  Color::hex("#ef4444"), Color::hex("#84cc16"), Color::hex("#f97316")};
Color shade(int i) {
    static const float a[] = {0.86f, 0.46f, 0.24f};
    return T().text.with_alpha(a[i < 0 ? 0 : i > 2 ? 2 : i]);
}
const Color DANGER = Color::hex("#e5484d");
const Color DANGER_HI = Color::hex("#ee6a6e");
const Color ON_DANGER = Color::hex("#ffffff");
const Color GREEN = Color::hex("#23a55a");
const Color AMBER = Color::hex("#f5a524");

}
