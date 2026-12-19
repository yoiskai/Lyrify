#pragma once
#include <string>
#include <vector>

#include "gfx/color.h"
#include "gfx/d2d.h"

namespace ly::ui {

struct Theme {
    Color bg, side, card, card2, line, text, muted, faint, field, off, knob_off, hover, sel, seg, seg_line, toast,
        toast_fg;
    Color accent, accent_hi, on_accent;
    bool dark = true;
    std::string accent_name = "mono";
};

Theme& T();
void compute_theme(bool dark, const std::string& accent_name);
Theme make_theme(bool dark, const std::string& accent_name);
Theme blend_theme(const Theme& a, const Theme& b, double t);
void set_theme(const Theme& t);
bool system_dark();

struct Accent {
    const char* name;
    const char* color;
    const char* hover;
    const char* on;
};
const std::vector<Accent>& accents();
Color accent_swatch(const std::string& name);
bool is_custom_accent(const std::string& name);

struct Fonts {
    gfx::Font h1, h2, brand, nav, body, bodyb, small, tiny, lyric, lyric_l, stat, hero, btn, icon, icon_s, icon_xs,
        icon_l, emoji;
};
const Fonts& F();
gfx::Font with_size(gfx::Font f, float pt);
inline float pt(float points) { return points * 96.0f / 72.0f; }

enum class Glass { Panel, Card, Raised, Inset, Content };
void paint_glass(gfx::Canvas& c, gfx::RectF r, float radius, Glass kind, float boost = 0, float opacity = 1);
void paint_backdrop(gfx::Canvas& c, gfx::RectF r);
gfx::RectF snap_px(gfx::Canvas& c, gfx::RectF r);
void paint_brackets(gfx::Canvas& c, gfx::RectF r, Color col, float pad = 5, float len = 9, float width = 1.6f);
Color bracket_color();
float& glass_see_through();
float& glass_alpha();
Color& card_tint();
float& card_alpha();
Color& bg_tint();
extern const std::vector<Color> VIVID;
Color shade(int i);
extern const Color DANGER, DANGER_HI, ON_DANGER, GREEN, AMBER;

namespace glyph {
inline constexpr const char* NOW = "\xEE\xA3\x96";
inline constexpr const char* ACC = "\xEE\x9D\xBB";
inline constexpr const char* STATUS = "\xEE\xA2\xBD";
inline constexpr const char* LYR = "\xEE\xA3\x92";
inline constexpr const char* LOOK = "\xEE\x9E\x90";
inline constexpr const char* GEN = "\xEE\x9C\x93";
inline constexpr const char* PLAY = "\xEE\x9D\xA8";
inline constexpr const char* EYE = "\xEE\x9E\xB3";
inline constexpr const char* HIDE = "\xEE\xB4\x9A";
inline constexpr const char* ADD = "\xEE\x9C\x90";
inline constexpr const char* REMOVE = "\xEE\x9C\xB8";
inline constexpr const char* FOLDER = "\xEE\xA2\xB7";
inline constexpr const char* SHIELD = "\xEE\xA8\x98";
inline constexpr const char* NOTE = "\xEE\xB1\x8F";
inline constexpr const char* INFO = "\xEE\xA5\x86";
inline constexpr const char* CHECK = "\xEE\x9C\xBE";
inline constexpr const char* WARN = "\xEE\x9E\xBA";
inline constexpr const char* PERSON = "\xEE\x9D\xBB";
inline constexpr const char* STATS = "\xEE\xA7\x92";
inline constexpr const char* MIN = "\xEE\xA4\xA1";
inline constexpr const char* MAX = "\xEE\xA4\xA2";
inline constexpr const char* RESTORE = "\xEE\xA4\xA3";
inline constexpr const char* CLOSE = "\xEE\xA2\xBB";
inline constexpr const char* PREV = "\xEE\xA2\x92";
inline constexpr const char* NEXT = "\xEE\xA2\x93";
inline constexpr const char* PLAY_M = "\xEE\x9D\xA8";
inline constexpr const char* PAUSE_M = "\xEE\x9D\xA9";
inline constexpr const char* OVERLAY = "\xEE\xA2\xA7";
inline constexpr const char* MINUS = "\xEE\x9C\xB8";
inline constexpr const char* PLUS = "\xEE\x9C\x90";
inline constexpr const char* COPY_L = "\xEE\xA3\x88";
inline constexpr const char* CENTER = "\xEE\xA2\x95";
inline constexpr const char* SEARCH = "\xEE\x9C\xA1";
inline constexpr const char* REFRESH = "\xEE\x9C\xAC";
inline constexpr const char* PEOPLE = "\xEE\x9C\x96";
inline constexpr const char* CLOCK = "\xEE\xA0\xA3";
inline constexpr const char* SAVE = "\xEE\x9D\x8E";
}

}
