#include "ui/controls.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "core/text.h"
#include "core/timeutil.h"
#include "ui/window.h"

namespace ly::ui {

static const Color BLACK = Color::hex("#000000");

Button::Button(std::string text, std::function<void()> cmd, Kind kind, const char* icon, float height, float width,
               std::optional<gfx::Font> f, float radius_)
    : command(std::move(cmd)), font(f ? *f : F().btn), icon_font(F().icon_s), radius(radius_), text_(std::move(text)),
      icon_(icon ? icon : ""), kind_(kind), prev_kind_(kind) {
    fixed_h = height;
    if (width > 0) fixed_w = width;
}

SizeF Button::measure_self(float) {
    float tw = gfx::measure(text_, font).w;
    if (!icon_.empty()) tw += 24;
    return {std::ceil(tw + 34), fixed_h};
}

Button::Cols Button::colors(Kind k) const {
    const Theme& t = T();
    switch (k) {
    case Primary:
        return {t.accent, t.accent_hi, t.on_accent};
    case Danger: return {DANGER, DANGER_HI, ON_DANGER};
    case Chip: return {t.card2, mix(t.card2, t.text, 0.12), t.text};
    case Ghost: return {t.card2.with_alpha(0), t.card2, mix(t.muted, t.text, hp_)};
    default: return {t.card2, mix(t.card2, t.text, 0.09), t.text};
    }
}

Color Button::current_bg() const {
    Cols a = colors(prev_kind_), b = colors(kind_);
    Color base = mix(a.base, b.base, kp_), hov = mix(a.hov, b.hov, kp_);
    Color c = mix(base, hov, hp_);
    if (pp_ > 0) c = mix(c, BLACK.with_alpha(std::max(c.a, 0.6f)), 0.18 * pp_);
    return c;
}

Color Button::current_fg() const {
    Color fg = mix(colors(prev_kind_).fg, colors(kind_).fg, kp_);
    if (!enabled_) fg = mix(fg, current_bg().a < 0.05f ? T().card : current_bg(), 0.45);
    return fg;
}

void Button::fade_hover(int ms) {
    float start = hp_, end = (hovered() && enabled_) ? 1.0f : 0.0f;
    float ps = pp_;
    animate("btn", ms, [this, start, end, ps](double t) {
        hp_ = start + (end - start) * static_cast<float>(t);
        pp_ = ps * static_cast<float>(1 - t);
        invalidate();
    });
}

void Button::on_enter() { fade_hover(140); }
void Button::on_leave() { fade_hover(220); }

void Button::on_down(const MouseEv& e) {
    if (e.button == 0 && enabled_) {
        pp_ = 1;
        invalidate();
    }
}

void Button::on_up(const MouseEv& e, bool inside) {
    if (e.button != 0) return;
    fade_hover(160);
    if (inside && enabled_ && command) {
        auto cmd = command;
        cmd();
    }
}

void Button::update_look(std::optional<std::string> text, std::optional<Kind> kind, std::optional<std::string> icon,
                         std::optional<bool> enabled) {
    bool re = false;
    if (text && *text != text_) {
        text_ = *text;
        re = true;
    }
    if (icon && *icon != icon_) {
        bool swap = !icon_.empty() && !icon->empty() && anim().enabled && rect.w > 0;
        old_icon_ = swap ? icon_ : std::string();
        icon_ = *icon;
        if (swap) {
            ip_ = 0;
            animate("iswap", 320, [this](double t) {
                ip_ = static_cast<float>(t);
                if (t >= 1) old_icon_.clear();
                invalidate();
            });
        }
        re = (icon_.empty() != old_icon_.empty()) || !swap;
    }
    if (enabled) enabled_ = *enabled;
    if (kind && *kind != kind_) {
        prev_kind_ = kp_ >= 1 ? kind_ : prev_kind_;
        kind_ = *kind;
        kp_ = 0;
        animate("btnk", 260, [this](double t) {
            kp_ = static_cast<float>(t);
            if (t >= 1) prev_kind_ = kind_;
            invalidate();
        });
    }
    if (re && fixed_w < 0) relayout();
    else invalidate();
}

static bool glass_kind(Button::Kind k) {
    return k == Button::Secondary || k == Button::Chip || k == Button::Ghost;
}

struct PressScale {
    Canvas& c;
    D2D1_MATRIX_3X2_F old{};
    bool on;
    PressScale(Canvas& cv, RectF r, float press) : c(cv), on(press > 0.001f) {
        if (!on) return;
        c.rt()->GetTransform(&old);
        float k = 1.0f - 0.035f * press;
        c.rt()->SetTransform(D2D1::Matrix3x2F::Scale(k, k, D2D1::Point2F(r.cx(), r.cy())) * old);
    }
    ~PressScale() {
        if (on) c.rt()->SetTransform(old);
    }
};

void Button::paint(Canvas& c) {
    PressScale ps(c, rect, pp_);
    float rad = std::min(radius, rect.h / 2);
    auto draw = [&](Kind k, float op) {
        if (op <= 0.003f) return;
        float press = pp_ * 0.6f;
        if (k == Primary) paint_glass(c, rect, rad, Glass::Raised, hp_ - press, op);
        else if (k == Ghost) paint_glass(c, rect, rad, Glass::Card, 0.5f, op * hp_);
        else paint_glass(c, rect, rad, Glass::Card, hp_ * 1.2f - press, op);
    };
    if (glass_kind(kind_) && (kp_ >= 1 || glass_kind(prev_kind_))) {
        if (kp_ < 1) draw(prev_kind_, 1 - kp_);
        draw(kind_, kp_ < 1 ? kp_ : 1.0f);
    } else {
        Color bg = current_bg();
        if (bg.a > 0.003f) c.fill_rrect(rect, rad, bg);
    }
    if (hp_ > 0.01f && enabled_ && !text_.empty() && kind_ != Ghost)
        paint_brackets(c, snap_px(c, rect), bracket_color().with_alpha(hp_ * 0.9f), 2 + 5 * (1 - hp_), 6, 1.5f);
    Color fg = current_fg();
    float tw = gfx::measure(text_, font).w;
    float iw = icon_.empty() ? 0 : 24.0f;
    float x = rect.x + (rect.w - tw - iw) / 2;
    if (!icon_.empty()) paint_icon(c, {x, rect.y + 1, 24, rect.h}, HAlign::Left, fg);
    c.text(text_, font, {x + iw, rect.y, tw + 2, rect.h}, fg, HAlign::Left, VAlign::Middle);
}

IconButton::IconButton(const char* icon, std::function<void()> cmd, Kind kind, float size, std::optional<gfx::Font> f)
    : Button("", std::move(cmd), kind, icon, size, size, std::nullopt, size / 2) {
    icon_font = f ? *f : F().icon_s;
}

void IconButton::paint(Canvas& c) {
    PressScale ps(c, rect, pp_);
    float rad = std::min(radius, rect.w / 2);
    if (glass_kind(kind_)) {
        if (kind_ == Primary) paint_glass(c, rect, rad, Glass::Raised, hp_ - pp_ * 0.6f);
        else if (kind_ == Ghost) paint_glass(c, rect, rad, Glass::Card, 0.5f, hp_);
        else paint_glass(c, rect, rad, Glass::Card, hp_ * 1.2f);
    } else {
        Color bg = current_bg();
        if (bg.a > 0.003f) c.fill_rrect(rect, rad, bg);
    }
    paint_icon(c, rect.moved(0, 1), HAlign::Center, current_fg());
}

void Button::paint_icon(Canvas& c, RectF box, HAlign h, Color fg) {
    if (ip_ >= 1 || old_icon_.empty()) {
        c.text(icon_, icon_font, box, fg, h, VAlign::Middle);
        return;
    }
    float e = static_cast<float>(ease_out(ip_));
    float cx = h == HAlign::Center ? box.cx() : box.x + icon_font.size * 0.54f, cy = box.cy();
    D2D1_MATRIX_3X2_F old;
    c.rt()->GetTransform(&old);
    auto at = [&](float scale, float turn) {
        c.rt()->SetTransform(D2D1::Matrix3x2F::Rotation(turn, D2D1::Point2F(cx, cy)) *
                             D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(cx, cy)) * old);
    };
    at(1 - 0.5f * e, -70 * e);
    c.text(old_icon_, icon_font, box, fg.with_alpha(fg.a * (1 - e)), h, VAlign::Middle);
    at(0.5f + 0.5f * e, 70 * (1 - e));
    c.text(icon_, icon_font, box, fg.with_alpha(fg.a * e), h, VAlign::Middle);
    c.rt()->SetTransform(old);
}

Toggle::Toggle(BoolVar* v, bool en) : var(v), enabled(en), p_(v->get() ? 1.0f : 0.0f) {
    fixed_w = 44;
    fixed_h = 24;
    subs.push_back(var->watch([this] {
        float start = p_, end = var->get() ? 1.0f : 0.0f;
        animate("tg", 200, [this, start, end](double t) {
            p_ = start + (end - start) * static_cast<float>(t);
            invalidate();
        });
    }));
}

void Toggle::on_down(const MouseEv& e) {
    if (enabled && e.button == 0) var->set(!var->get());
}

void Toggle::paint(Canvas& c) {
    const Theme& t = T();
    Color track = mix(t.off, t.accent, p_), knob = mix(t.knob_off, t.on_accent, p_);
    if (!enabled) {
        track = mix(track, t.card, 0.5);
        knob = mix(knob, t.card, 0.5);
    }
    RectF r{rect.x, rect.y + (rect.h - 22) / 2, 42, 22};
    c.fill_rrect(r, 3, track);
    float k = 12, stretch = 7 * std::sin(3.14159f * std::clamp(p_, 0.0f, 1.0f));
    float x0 = r.x + 5 + (r.w - 10 - k) * p_ - stretch / 2;
    c.fill_rect({x0, r.cy() - k / 2, k + stretch, k}, knob);
}

std::wstring TextEditor::shown() const { return secret ? std::wstring(buf.size(), L'\x2022') : buf; }

void TextEditor::erase_sel() {
    if (!has_sel()) return;
    int a = std::min(caret, anchor), b = std::max(caret, anchor);
    buf.erase(static_cast<size_t>(a), static_cast<size_t>(b - a));
    caret = anchor = a;
}

void TextEditor::insert(const std::wstring& s) {
    erase_sel();
    std::wstring clean;
    for (wchar_t ch : s) {
        if (multiline && ch == L'\n') clean += ch;
        else if (ch != L'\r' && ch != L'\n' && ch != L'\t') clean += ch;
    }
    buf.insert(static_cast<size_t>(caret), clean);
    caret += static_cast<int>(clean.size());
    anchor = caret;
}

static bool wordch(wchar_t c) { return std::iswalnum(c) || c == L'_'; }

int TextEditor::word_left(int i) const {
    while (i > 0 && !wordch(buf[i - 1])) --i;
    while (i > 0 && wordch(buf[i - 1])) --i;
    return i;
}

int TextEditor::word_right(int i) const {
    int n = static_cast<int>(buf.size());
    while (i < n && !wordch(buf[i])) ++i;
    while (i < n && wordch(buf[i])) ++i;
    return i;
}

int TextEditor::key(unsigned vk, bool ctrl, bool shift) {
    int n = static_cast<int>(buf.size());
    auto move = [&](int to) {
        caret = std::clamp(to, 0, n);
        if (!shift) anchor = caret;
        return 2;
    };
    switch (vk) {
    case VK_LEFT:
        if (!shift && has_sel()) return move(std::min(caret, anchor)), anchor = caret, 2;
        return move(ctrl ? word_left(caret) : caret - 1);
    case VK_RIGHT:
        if (!shift && has_sel()) return move(std::max(caret, anchor)), anchor = caret, 2;
        return move(ctrl ? word_right(caret) : caret + 1);
    case VK_HOME: return move(0);
    case VK_END: return move(n);
    case VK_BACK:
        if (has_sel()) erase_sel();
        else if (caret > 0) {
            int to = ctrl ? word_left(caret) : caret - 1;
            buf.erase(static_cast<size_t>(to), static_cast<size_t>(caret - to));
            caret = anchor = to;
        } else return 2;
        return 1;
    case VK_DELETE:
        if (has_sel()) erase_sel();
        else if (caret < n) {
            int to = ctrl ? word_right(caret) : caret + 1;
            buf.erase(static_cast<size_t>(caret), static_cast<size_t>(to - caret));
            anchor = caret;
        } else return 2;
        return 1;
    }
    if (ctrl) {
        switch (vk) {
        case 'A': select_all(); return 2;
        case 'C':
        case 'X': {
            if (!has_sel() || secret) return 2;
            int a = std::min(caret, anchor), b = std::max(caret, anchor);
            clipboard_set(narrow(buf.substr(static_cast<size_t>(a), static_cast<size_t>(b - a))));
            if (vk == 'X') {
                erase_sel();
                return 1;
            }
            return 2;
        }
        case 'V': insert(widen(clipboard_get())); return 1;
        }
    }
    return 0;
}

bool TextEditor::chr(wchar_t ch) {
    if (ch < 32) return false;
    insert(std::wstring(1, ch));
    return true;
}

float TextEditor::text_x(RectF box, float tw) const {
    if (align == HAlign::Center && tw <= box.w) return box.x + (box.w - tw) / 2;
    if (align == HAlign::Right && tw <= box.w) return box.r() - tw;
    return box.x - scroll;
}

int TextEditor::index_at(float x, RectF box) {
    gfx::TextLayout tl;
    std::wstring s = shown();
    tl.set(narrow(s), font, gfx::kInf, false);
    float x0 = text_x(box, tl.size().w);
    return std::clamp(tl.hit_index(x - x0, 0), 0, static_cast<int>(buf.size()));
}

void TextEditor::mouse_down(float x, RectF box, int clicks, bool shift) {
    if (clicks >= 2) {
        if (secret) select_all();
        else {
            int i = index_at(x, box);
            anchor = (i > 0 && wordch(buf[i - 1])) ? word_left(i) : i;
            caret = word_right(i);
        }
        dragging = false;
        return;
    }
    caret = index_at(x, box);
    if (!shift) anchor = caret;
    dragging = true;
}

void TextEditor::mouse_drag(float x, RectF box) {
    if (dragging) caret = index_at(x, box);
}

void TextEditor::paint(Canvas& c, RectF box, Color text, Color sel_bg, Color sel_fg, bool focused) {
    gfx::TextLayout tl;
    std::wstring s = shown();
    tl.set(narrow(s), font, gfx::kInf, false);
    float tw = tl.size().w;
    float cx = tl.caret_x(caret);
    if (align == HAlign::Left || tw > box.w) {
        if (cx - scroll > box.w - 2) scroll = cx - box.w + 2;
        if (cx - scroll < 0) scroll = cx;
        scroll = std::clamp(scroll, 0.0f, std::max(0.0f, tw - box.w + 2));
    } else {
        scroll = 0;
    }
    float x0 = text_x(box, tw);
    float y0 = box.y + (box.h - tl.size().h) / 2;
    c.push_clip({box.x - 1, box.y, box.w + 3, box.h});
    if (has_sel() && focused) {
        float a = tl.caret_x(std::min(caret, anchor)), b = tl.caret_x(std::max(caret, anchor));
        c.fill_rect({x0 + a, y0, b - a, tl.size().h}, sel_bg);
    }
    c.layout(tl, x0, y0, text);
    if (has_sel() && focused) {
        float a = tl.caret_x(std::min(caret, anchor)), b = tl.caret_x(std::max(caret, anchor));
        c.push_clip({x0 + a, y0, b - a, tl.size().h});
        c.layout(tl, x0, y0, sel_fg);
        c.pop_clip();
    }
    if (focused && (GetTickCount64() / 530) % 2 == 0)
        c.fill_rect({std::round(x0 + cx), y0 + 1, 1, tl.size().h - 2}, text);
    c.pop_clip();
}

Field::Field(StrVar* v, bool secret, float width, HAlign justify, std::optional<gfx::Font> f) : var(v), secret_(secret) {
    fixed_h = 38;
    if (width > 0) fixed_w = width;
    ed_.font = f ? *f : F().body;
    ed_.secret = secret;
    ed_.align = justify;
    pull();
    ed_.caret = ed_.anchor = static_cast<int>(ed_.buf.size());
    subs.push_back(var->watch([this] {
        if (!pushing_) {
            pull();
            invalidate();
        }
    }));
}

void Field::pull() {
    std::wstring w = widen(var->get());
    if (w != ed_.buf) {
        ed_.buf = w;
        int n = static_cast<int>(w.size());
        ed_.caret = std::min(ed_.caret, n);
        ed_.anchor = std::min(ed_.anchor, n);
    }
}

void Field::push() {
    pushing_ = true;
    var->set(narrow(ed_.buf));
    pushing_ = false;
}

RectF Field::text_box() const {
    float right = secret_ ? 40.0f : 13.0f;
    if (!badge.empty()) right = gfx::measure(badge, F().tiny).w + 26;
    float left = icon ? 34.0f : 13.0f;
    return {rect.x + left, rect.y, std::max(10.0f, rect.w - left - right), rect.h};
}

RectF Field::eye_box() const { return {rect.r() - 36, rect.y, 30, rect.h}; }

Cursor Field::cursor() const { return eye_hover_ ? Cursor::Hand : Cursor::IBeam; }

void Field::on_move(const MouseEv& e) {
    bool h = secret_ && eye_box().contains(e.x, e.y);
    if (h != eye_hover_) {
        eye_hover_ = h;
        invalidate();
    }
}

void Field::on_leave() {
    if (eye_hover_) {
        eye_hover_ = false;
        invalidate();
    }
}

void Field::on_down(const MouseEv& e) {
    if (secret_ && eye_box().contains(e.x, e.y)) {
        revealed_ = !revealed_;
        ed_.secret = !revealed_;
        invalidate();
        return;
    }
    ed_.mouse_down(e.x, text_box(), e.clicks, e.shift);
    invalidate();
}

void Field::on_drag(const MouseEv& e) {
    ed_.mouse_drag(e.x, text_box());
    invalidate();
}

void Field::on_up(const MouseEv&, bool) { ed_.dragging = false; }

void Field::on_focus(bool on) {
    float start = focus_p_, end = on ? 1.0f : 0.0f;
    animate("fld", 180, [this, start, end](double t) {
        focus_p_ = start + (end - start) * static_cast<float>(t);
        invalidate();
    });
}

bool Field::on_key(unsigned vk, bool ctrl, bool shift) {
    if (vk == VK_RETURN) {
        if (on_enter_key) {
            on_enter_key();
            return true;
        }
        return false;
    }
    if (vk == VK_ESCAPE) {
        if (Window* w = window()) w->set_focus(nullptr);
        return true;
    }
    int r = ed_.key(vk, ctrl, shift);
    if (r == 1) push();
    if (r) invalidate();
    return r != 0;
}

void Field::on_char(wchar_t ch) {
    if (GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0) return;
    if (ed_.chr(ch)) {
        push();
        invalidate();
    }
}

void Field::paint(Canvas& c) {
    const Theme& t = T();
    RectF r{rect.x, rect.y + (rect.h - box_h) / 2, rect.w, box_h};
    paint_glass(c, r, box_r, Glass::Inset, focus_p_);
    if (error_) c.stroke_rrect(r.inset(0.5f), box_r - 0.5f, DANGER.with_alpha(0.85f), 1.5f);
    if (t.accent_name != "mono" && focus_p_ > 0)
        c.stroke_rrect(r.inset(0.5f), box_r - 0.5f, t.accent.with_alpha(focus_p_ * 0.8f));
    if (icon) c.text(icon, F().icon_s, {rect.x + 6, rect.y + 1, 26, rect.h}, t.muted, HAlign::Center, VAlign::Middle);
    if (!badge.empty()) {
        float bw = gfx::measure(badge, F().tiny).w + 12;
        RectF br{rect.r() - 8 - bw, rect.cy() - 10, bw, 20};
        c.fill_rrect(br, 5, t.card2);
        c.stroke_rrect(br.inset(0.5f), 4.5f, t.line);
        c.text(badge, F().tiny, br, t.muted, HAlign::Center, VAlign::Middle);
    }
    RectF tb = text_box();
    if (ed_.buf.empty() && !placeholder.empty() && !focused())
        c.text(placeholder, ed_.font, tb, t.faint, ed_.align, VAlign::Middle, false, true);
    ed_.paint(c, tb, t.text, t.accent, t.on_accent, focused());
    if (secret_)
        c.text(revealed_ ? glyph::HIDE : glyph::EYE, F().icon_s, {rect.r() - 36, rect.y + 1, 30, rect.h},
               eye_hover_ ? t.text : t.muted, HAlign::Center, VAlign::Middle);
}

Stepper::Stepper(StrVar* v, int lo_, int hi_, int step_) : var(v), lo(lo_), hi(hi_), step(step_) {
    fixed_w = 140;
    fixed_h = 36;
    ed_.font = F().bodyb;
    ed_.align = HAlign::Center;
    pull();
    subs.push_back(var->watch([this] {
        if (!pushing_) {
            pull();
            invalidate();
        }
    }));
}

void Stepper::pull() {
    std::wstring w = widen(var->get());
    if (w != ed_.buf) {
        ed_.buf = w;
        ed_.caret = ed_.anchor = static_cast<int>(w.size());
    }
}

void Stepper::push() {
    pushing_ = true;
    var->set(narrow(ed_.buf));
    pushing_ = false;
}

void Stepper::bump(int d) {
    int v = lo;
    try {
        v = std::stoi(trim(var->get()));
    } catch (...) {
        v = lo;
    }
    var->set(std::to_string(std::clamp(v + d * step, lo, hi)));
}

int Stepper::which(float x) const {
    if (x < rect.x + 38) return -1;
    if (x > rect.r() - 38) return 1;
    return 0;
}

RectF Stepper::text_box() const { return {rect.x + 42, rect.y, rect.w - 84, rect.h}; }

void Stepper::on_move(const MouseEv& e) {
    int w = which(e.x);
    if (w != which_) {
        which_ = w;
        invalidate();
    }
}

void Stepper::on_leave() {
    which_ = 0;
    invalidate();
}

void Stepper::on_down(const MouseEv& e) {
    int w = which(e.x);
    if (w) {
        bump(w);
        return;
    }
    ed_.mouse_down(e.x, text_box(), e.clicks, e.shift);
    invalidate();
}

void Stepper::on_drag(const MouseEv& e) {
    ed_.mouse_drag(e.x, text_box());
    invalidate();
}

void Stepper::on_focus(bool) { invalidate(); }

bool Stepper::on_key(unsigned vk, bool ctrl, bool shift) {
    if (vk == VK_UP) return bump(1), true;
    if (vk == VK_DOWN) return bump(-1), true;
    if (vk == VK_RETURN || vk == VK_ESCAPE) {
        if (Window* w = window()) w->set_focus(nullptr);
        return true;
    }
    int r = ed_.key(vk, ctrl, shift);
    if (r == 1) push();
    if (r) invalidate();
    return r != 0;
}

void Stepper::on_char(wchar_t ch) {
    if (GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0) return;
    if (ed_.chr(ch)) {
        push();
        invalidate();
    }
}

void Stepper::paint(Canvas& c) {
    const Theme& t = T();
    paint_glass(c, rect, 12, Glass::Inset, focused() ? 1.0f : 0.0f);
    float bx[2] = {rect.x + 20, rect.r() - 20};
    if (which_) {
        float x = bx[which_ < 0 ? 0 : 1];
        paint_glass(c, {x - 14, rect.cy() - 14, 28, 28}, 9, Glass::Card, 1.0f);
    }
    c.text(glyph::REMOVE, F().icon_xs, {bx[0] - 14, rect.y + 1, 28, rect.h}, t.muted, HAlign::Center, VAlign::Middle);
    c.text(glyph::ADD, F().icon_xs, {bx[1] - 14, rect.y + 1, 28, rect.h}, t.muted, HAlign::Center, VAlign::Middle);
    ed_.paint(c, text_box(), t.text, t.accent, t.on_accent, focused());
}

Segmented::Segmented(StrVar* v, std::vector<std::pair<std::string, std::string>> opts)
    : var(v), options(std::move(opts)) {
    fixed_h = 36;
    subs.push_back(var->watch([this] {
        float start = x_, end = 3 + seg_w() * index();
        animate("seg", 260, [this, start, end](double t) {
            x_ = start + (end - start) * static_cast<float>(t);
            invalidate();
        });
    }));
}

float Segmented::seg_w() const {
    float m = 0;
    for (auto& [v, l] : options) m = std::max(m, gfx::measure(l, F().btn).w);
    return std::ceil(m) + 30;
}

int Segmented::index() const {
    for (size_t i = 0; i < options.size(); ++i)
        if (options[i].first == var->get()) return static_cast<int>(i);
    return 0;
}

SizeF Segmented::measure_self(float) { return {seg_w() * options.size() + 6, 36}; }

void Segmented::on_down(const MouseEv& e) {
    if (e.button) return;
    int i = static_cast<int>(std::floor((e.x - rect.x - 3) / seg_w()));
    if (i >= 0 && i < static_cast<int>(options.size())) var->set(options[i].first);
}

void Segmented::paint(Canvas& c) {
    const Theme& t = T();
    float sw = seg_w();
    if (x_ < 0 || !anim().running(akey_of("seg"))) x_ = 3 + sw * index();
    paint_glass(c, rect, 12, Glass::Inset);
    RectF pill{rect.x + x_, rect.y + 3, sw, rect.h - 6};
    c.fill_rrect(pill, 9, t.sel);
    paint_brackets(c, pill, bracket_color(), 1.5f, 6, 1.5f);
    int sel = index();
    for (size_t i = 0; i < options.size(); ++i)
        c.text(options[i].second, F().btn, {rect.x + 3 + sw * i, rect.y, sw, rect.h},
               static_cast<int>(i) == sel ? t.text : t.muted, HAlign::Center, VAlign::Middle);
}

static constexpr float SW_D = 22, SW_RING = 5, SW_GAP = 8, SW_CELL = SW_D + 2 * SW_RING;

Swatches::Swatches(std::string cur, std::function<void(const std::string&)> cmd)
    : current(std::move(cur)), command(std::move(cmd)) {}

static void paint_custom_dot(Canvas& c, float cx, float cy, float r, const Color* picked) {
    const int N = 36;
    for (int i = 0; i < N; ++i) {
        double h = i / static_cast<double>(N);
        auto hue = [](double h) {
            double r = std::clamp(std::abs(h * 6 - 3) - 1, 0.0, 1.0), g = std::clamp(2 - std::abs(h * 6 - 2), 0.0, 1.0),
                   b = std::clamp(2 - std::abs(h * 6 - 4), 0.0, 1.0);
            return Color{static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), 1};
        };
        c.arc(cx, cy, r - 1.6f, static_cast<float>(h * 360), 360.0f / N + 1.5f, hue(h), 3.2f);
    }
    if (picked) c.fill_ellipse(cx, cy, r - 4.5f, r - 4.5f, *picked);
    else {
        c.line(cx - 3.5f, cy, cx + 3.5f, cy, T().text, 1.6f);
        c.line(cx, cy - 3.5f, cx, cy + 3.5f, T().text, 1.6f);
    }
}

SizeF Swatches::measure_self(float) {
    float n = static_cast<float>(accents().size() + 1);
    return {n * SW_CELL + (n - 1) * SW_GAP, SW_CELL};
}

int Swatches::at(float x) const {
    float lx = x - rect.x;
    int i = static_cast<int>(std::floor(lx / (SW_CELL + SW_GAP)));
    if (i >= 0 && i <= static_cast<int>(accents().size()) && lx - i * (SW_CELL + SW_GAP) <= SW_CELL) return i;
    return -1;
}

void Swatches::on_move(const MouseEv& e) {
    int h = at(e.x);
    if (h != hover_) {
        hover_ = h;
        invalidate();
    }
}

void Swatches::on_leave() {
    hover_ = -1;
    invalidate();
}

void Swatches::on_down(const MouseEv& e) {
    int i = at(e.x);
    if (i < 0) return;
    if (i == static_cast<int>(accents().size())) {
        if (on_custom) on_custom({rect.x + i * (SW_CELL + SW_GAP), rect.y, SW_CELL, SW_CELL});
        return;
    }
    std::string name = accents()[i].name;
    if (name != current) {
        current = name;
        invalidate();
        if (command) command(name);
    }
}

void Swatches::paint(Canvas& c) {
    const Theme& t = T();
    auto& acc = accents();
    for (size_t i = 0; i < acc.size(); ++i) {
        float cx = rect.x + i * (SW_CELL + SW_GAP) + SW_CELL / 2, cy = rect.cy();
        std::string name = acc[i].name;
        if (name == current || static_cast<int>(i) == hover_) {
            Color ring = name == current ? t.text : t.faint;
            c.stroke_ellipse(cx, cy, SW_CELL / 2 - 1, SW_CELL / 2 - 1, ring, 2);
        }
        c.fill_ellipse(cx, cy, SW_D / 2, SW_D / 2, accent_swatch(name));
        if (name == "mono") c.stroke_ellipse(cx, cy, SW_D / 2 - 0.5f, SW_D / 2 - 0.5f, t.seg_line);
    }
    size_t i = acc.size();
    float cx = rect.x + i * (SW_CELL + SW_GAP) + SW_CELL / 2, cy = rect.cy();
    bool mine = is_custom_accent(current);
    if (mine || static_cast<int>(i) == hover_)
        c.stroke_ellipse(cx, cy, SW_CELL / 2 - 1, SW_CELL / 2 - 1, mine ? t.text : t.faint, 2);
    Color pc = mine ? Color::hex(current) : Color{};
    paint_custom_dot(c, cx, cy, SW_D / 2 + 1, mine ? &pc : nullptr);
}

static constexpr float CD_CELL = 30, CD_D = 20;

ColorDots::ColorDots(StrVar* v, std::vector<std::string> cols) : var(v), colors(std::move(cols)) {
    fixed_h = CD_CELL;
    subs.push_back(var->watch([this] { invalidate(); }));
}

SizeF ColorDots::measure_self(float) { return {(colors.size() + 1) * CD_CELL, CD_CELL}; }

int ColorDots::at(float x) const {
    int i = static_cast<int>((x - rect.x) / CD_CELL);
    return (i >= 0 && i <= static_cast<int>(colors.size())) ? i : -1;
}

void ColorDots::on_move(const MouseEv& e) {
    int h = at(e.x);
    if (h != hover_) {
        hover_ = h;
        invalidate();
    }
}

void ColorDots::on_leave() {
    hover_ = -1;
    invalidate();
}

void ColorDots::on_down(const MouseEv& e) {
    int i = at(e.x);
    if (i < 0 || e.button != 0) return;
    if (i == static_cast<int>(colors.size())) {
        if (on_custom) on_custom({rect.x + i * CD_CELL, rect.y, CD_CELL, CD_CELL});
        return;
    }
    var->set(i == 0 ? std::string() : colors[i]);
}

void ColorDots::paint(Canvas& c) {
    const Theme& t = T();
    std::string cur = var->get();
    for (size_t i = 0; i < colors.size(); ++i) {
        float cx = rect.x + i * CD_CELL + CD_CELL / 2, cy = rect.cy();
        bool sel = cur.empty() ? i == 0 : cur == colors[i];
        if (sel || static_cast<int>(i) == hover_)
            c.stroke_ellipse(cx, cy, CD_CELL / 2 - 2, CD_CELL / 2 - 2, sel ? t.text : t.faint, 2);
        c.fill_ellipse(cx, cy, CD_D / 2, CD_D / 2, mix(Color::hex(colors[i].c_str()), Color::hex("#ffffff"), 0.12));
        c.stroke_ellipse(cx, cy, CD_D / 2 - 0.5f, CD_D / 2 - 0.5f, Color::hex("#ffffff").with_alpha(0.18f));
    }
    size_t i = colors.size();
    float cx = rect.x + i * CD_CELL + CD_CELL / 2, cy = rect.cy();
    bool mine = !cur.empty() && std::find(colors.begin(), colors.end(), cur) == colors.end();
    if (mine || static_cast<int>(i) == hover_)
        c.stroke_ellipse(cx, cy, CD_CELL / 2 - 2, CD_CELL / 2 - 2, mine ? t.text : t.faint, 2);
    Color pc = mine ? mix(Color::hex(cur.c_str()), Color::hex("#ffffff"), 0.12) : Color{};
    paint_custom_dot(c, cx, cy, CD_D / 2 + 1, mine ? &pc : nullptr);
}

Slider::Slider(StrVar* v, int lo_, int hi_, std::string suf, float width)
    : var(v), lo(lo_), hi(hi_), suffix(std::move(suf)) {
    fixed_w = width;
    fixed_h = 28;
    subs.push_back(var->watch([this] { invalidate(); }));
}

int Slider::value() const {
    try {
        return std::clamp(std::stoi(var->get()), lo, hi);
    } catch (...) {
        return hi;
    }
}

RectF Slider::track() const { return {rect.x + 8, rect.cy() - 2, rect.w - 64, 4}; }

void Slider::set_from(float x) {
    RectF tr = track();
    float k = std::clamp((x - tr.x) / std::max(1.0f, tr.w), 0.0f, 1.0f);
    int v = lo + static_cast<int>(std::lround(k * (hi - lo)));
    if (std::to_string(v) != var->get()) var->set(std::to_string(v));
}

void Slider::on_down(const MouseEv& e) {
    if (e.button == 0) set_from(e.x);
}

void Slider::on_drag(const MouseEv& e) { set_from(e.x); }

bool Slider::on_wheel(float delta, const MouseEv&) {
    int v = std::clamp(value() + (delta > 0 ? 5 : -5), lo, hi);
    var->set(std::to_string(v));
    return true;
}

void Slider::paint(Canvas& c) {
    const Theme& t = T();
    RectF tr = track();
    float k = static_cast<float>(value() - lo) / std::max(1, hi - lo);
    c.fill_rrect(tr, 2, t.off);
    c.fill_rrect({tr.x, tr.y, tr.w * k, tr.h}, 2, t.accent);
    float kx = tr.x + tr.w * k;
    c.fill_ellipse(kx, tr.cy(), 8, 8, t.accent);
    c.stroke_ellipse(kx, tr.cy(), 8, 8, Color::hex("#000000").with_alpha(0.15f));
    c.text(std::to_string(value()) + suffix, F().bodyb, {tr.r() + 12, rect.y, 46, rect.h}, t.text, HAlign::Right,
           VAlign::Middle);
}

IconGrid::IconGrid(float cell_, std::function<void(const GridItem&)> click, std::function<void(const GridItem*)> hov,
                   bool round_, float max_h_)
    : cell(cell_), round(round_), max_h(max_h_), on_click(std::move(click)), on_hover(std::move(hov)) {}

void IconGrid::set_items(std::vector<GridItem> items) {
    bool same = items.size() == items_.size();
    if (same)
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].id != items_[i].id) same = false;
    items_ = std::move(items);
    if (!same) top_ = 0;
    hover_ = -1;
    relayout();
}

int IconGrid::cols() const {
    float w = rect.w > 1 ? rect.w : 620;
    return std::max(1, static_cast<int>((w - (max_h > 0 ? 8 : 0)) / cell));
}

float IconGrid::content_h(float w) const {
    int c = std::max(1, static_cast<int>((w - (max_h > 0 ? 8 : 0)) / cell));
    int rows = items_.empty() ? 0 : static_cast<int>((items_.size() + c - 1) / c);
    return rows * cell;
}

SizeF IconGrid::measure_self(float max_w) {
    float h = content_h(max_w);
    if (max_h > 0) h = std::min(h, max_h);
    return {max_w, std::max(1.0f, h)};
}

int IconGrid::index(float x, float y) const {
    float lx = x - rect.x, ly = y - rect.y + top_;
    int c = cols();
    if (lx < 0 || ly < 0 || lx >= c * cell) return -1;
    int i = static_cast<int>(ly / cell) * c + static_cast<int>(lx / cell);
    return i < static_cast<int>(items_.size()) ? i : -1;
}

void IconGrid::set_hover(int i) {
    if (i == hover_) return;
    hover_ = i;
    invalidate();
    if (on_hover) on_hover(i >= 0 ? &items_[i] : nullptr);
}

void IconGrid::on_move(const MouseEv& e) { set_hover(index(e.x, e.y)); }
void IconGrid::on_leave() { set_hover(-1); }

void IconGrid::on_up(const MouseEv& e, bool inside) {
    if (!inside || e.button) return;
    int i = index(e.x, e.y);
    if (i >= 0 && on_click) {
        GridItem it = items_[i];
        on_click(it);
    }
}

bool IconGrid::on_wheel(float delta, const MouseEv& e) {
    float ch = content_h(rect.w);
    if (max_h <= 0 || ch <= rect.h) return false;
    top_ = std::clamp(top_ - delta / 120 * cell, 0.0f, ch - rect.h);
    hover_ = -2;
    on_move(e);
    invalidate();
    return true;
}

void IconGrid::paint(Canvas& c) {
    const Theme& t = T();
    float C = cell;
    int nc = cols();
    float ch = content_h(rect.w);
    top_ = std::clamp(top_, 0.0f, std::max(0.0f, ch - rect.h));
    c.push_clip(rect);
    for (size_t i = 0; i < items_.size(); ++i) {
        float cx = rect.x + (i % nc) * C + C / 2;
        float cy = rect.y + (i / nc) * C + C / 2 - top_;
        if (cy + C / 2 < rect.y || cy - C / 2 > rect.b()) continue;
        const GridItem& it = items_[i];
        float d4 = C - 4;
        if (static_cast<int>(i) == hover_) c.fill_rrect({cx - d4 / 2, cy - d4 / 2, d4, d4}, 10, t.card2);
        if (it.selected) {
            float r = round ? d4 / 2 : 12;
            c.fill_rrect({cx - d4 / 2, cy - d4 / 2, d4, d4}, r, t.card);
            c.stroke_rrect({cx - d4 / 2 + 1, cy - d4 / 2 + 1, d4 - 2, d4 - 2}, r - 1, t.accent, 2);
        }
        float d = C - 12;
        RectF pr{cx - d / 2, cy - d / 2, d, d};
        if (it.img) {
            c.image(*it.img, pr, 1.0f, round ? d / 2 : 8);
        } else {
            c.fill_rrect(pr, round ? d / 2 : 8, t.card2);
            c.text(u8_head(it.text, 3), F().tiny, pr, t.muted, HAlign::Center, VAlign::Middle);
        }
        if (it.dim) c.fill_ellipse(cx + C / 2 - 12, cy - C / 2 + 8, 3, 3, DANGER);
    }
    c.pop_clip();
    if (max_h > 0) paint_thumb(c, rect, ch, top_);
}

ServerList::ServerList(float height, std::function<void(const GridItem&)> click) : on_click(std::move(click)) {
    fixed_h = height;
}

void ServerList::set_items(std::vector<GridItem> items, bool keep_scroll) {
    items_ = std::move(items);
    if (!keep_scroll) top_ = 0;
    hover_ = -1;
    invalidate();
}

int ServerList::index(float y) const {
    int i = static_cast<int>(std::floor((y - rect.y + top_) / row_));
    return i >= 0 && i < static_cast<int>(items_.size()) ? i : -1;
}

void ServerList::on_move(const MouseEv& e) {
    int i = index(e.y);
    if (i != hover_) {
        hover_ = i;
        invalidate();
    }
}

void ServerList::on_leave() {
    hover_ = -1;
    invalidate();
}

void ServerList::on_up(const MouseEv& e, bool inside) {
    if (!inside || e.button) return;
    int i = index(e.y);
    if (i >= 0 && on_click) {
        GridItem it = items_[i];
        on_click(it);
    }
}

bool ServerList::on_wheel(float delta, const MouseEv& e) {
    float ch = items_.size() * row_;
    if (ch <= rect.h) return false;
    top_ = std::clamp(top_ - delta / 120 * row_ * 1.5f, 0.0f, ch - rect.h);
    hover_ = index(e.y);
    invalidate();
    return true;
}

void ServerList::paint(Canvas& c) {
    const Theme& t = T();
    float R = row_, ch = items_.size() * R;
    top_ = std::clamp(top_, 0.0f, std::max(0.0f, ch - rect.h));
    float rw = rect.w - 10;
    c.push_clip(rect);
    for (size_t i = 0; i < items_.size(); ++i) {
        float y = rect.y + i * R - top_;
        if (y + R < rect.y || y > rect.b()) continue;
        const GridItem& it = items_[i];
        if (it.selected) {
            paint_glass(c, {rect.x, y + 2, rw, R - 4}, 10, Glass::Raised);
        } else if (static_cast<int>(i) == hover_) {
            paint_glass(c, {rect.x, y + 2, rw, R - 4}, 10, Glass::Card);
        }
        float cx = rect.x + 28, cy = y + R / 2;
        RectF pr{cx - 14, cy - 14, 28, 28};
        if (it.img) {
            c.image(*it.img, pr, 1.0f, 14);
        } else {
            c.fill_ellipse(cx, cy, 14, 14, t.card2);
            c.text(u8_head(it.text, 3), F().tiny, pr, t.muted, HAlign::Center, VAlign::Middle);
        }
        c.text(it.name, it.selected ? F().bodyb : F().body, {rect.x + 50, y, rw - 56, R},
               it.selected ? t.text : t.muted, HAlign::Left, VAlign::Middle, false, true);
    }
    c.pop_clip();
    paint_thumb(c, rect, ch, top_);
}

Nav::Nav(std::vector<NavItem> its, std::function<void(const std::string&)> cmd)
    : items(std::move(its)), command(std::move(cmd)) {}

void Nav::place() {
    ys_.assign(items.size(), 0.0f);
    float y = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].header) {
            if (i) y += 14;
            ys_[i] = y;
            y += hh_;
        } else {
            ys_[i] = y;
            y += ih_ + gap_;
        }
    }
    total_ = y;
}

SizeF Nav::measure_self(float max_w) {
    place();
    return {max_w, total_};
}

int Nav::index_at(float y) const {
    float ly = y - rect.y;
    for (size_t i = 0; i < items.size() && i < ys_.size(); ++i)
        if (!items[i].header && ly >= ys_[i] && ly <= ys_[i] + ih_) return static_cast<int>(i);
    return -1;
}

void Nav::fade_hover() {
    hp_.resize(items.size(), 0.0f);
    std::vector<float> from = hp_;
    animate("navh", 140, [this, from](double t) {
        hp_.resize(items.size(), 0.0f);
        for (size_t i = 0; i < hp_.size() && i < from.size(); ++i) {
            float to = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            hp_[i] = from[i] + (to - from[i]) * static_cast<float>(t);
        }
        invalidate();
    });
}

void Nav::on_move(const MouseEv& e) {
    int i = index_at(e.y);
    if (i != hover_) {
        hover_ = i;
        fade_hover();
    }
}

void Nav::on_leave() {
    hover_ = -1;
    fade_hover();
}

void Nav::on_down(const MouseEv& e) {
    if (e.button) return;
    int i = index_at(e.y);
    if (i >= 0 && command) {
        auto cmd = command;
        std::string k = items[i].key;
        cmd(k);
    }
}

void Nav::select(const std::string& key, bool anim_on) {
    place();
    int was = sel_;
    sel_ = -1;
    for (size_t i = 0; i < items.size(); ++i)
        if (!items[i].header && !key.empty() && items[i].key == key) sel_ = static_cast<int>(i);
    anim().cancel(akey("nav", this));
    if (sel_ < 0) {
        anim().cancel(akey("navsnap", this));
        snap_ = 1;
        invalidate();
        return;
    }
    if (!anim_on) {
        anim().cancel(akey("navsnap", this));
        snap_ = 1;
    }
    float start = sel_y_, end = ys_[sel_];
    if (anim_on && was != sel_) {
        animate("navsnap", 340, [this](double t) {
            snap_ = static_cast<float>(t);
            invalidate();
        });
    }
    if (anim_on && was >= 0 && was != sel_) {
        animate("nav", 260, [this, start, end](double t) {
            sel_y_ = start + (end - start) * static_cast<float>(t);
            invalidate();
        });
    } else {
        sel_y_ = end;
        invalidate();
    }
}

void Nav::paint(Canvas& c) {
    const Theme& t = T();
    if (ys_.size() != items.size()) place();
    hp_.resize(items.size(), 0.0f);
    for (size_t i = 0; i < items.size(); ++i)
        if (hp_[i] > 0.01f && static_cast<int>(i) != sel_ && !items[i].header) {
            RectF hr{rect.x, rect.y + ys_[i], rect.w, ih_};
            c.fill_rrect(hr, 8, t.hover.with_alpha(hp_[i]));
            paint_brackets(c, hr, bracket_color().with_alpha(hp_[i] * 0.3f), 4 + 4 * (1 - hp_[i]), 6, 1.2f);
        }
    if (sel_ >= 0) {
        RectF s{rect.x, rect.y + sel_y_, rect.w, ih_};
        c.fill_rrect(s, 8, t.sel);
        float k = static_cast<float>(ease_out(snap_));
        paint_brackets(c, s, bracket_color().with_alpha(0.35f + 0.65f * k), 4 + 7 * (1 - k), 8);
    }
    for (size_t i = 0; i < items.size(); ++i) {
        const NavItem& it = items[i];
        float y = rect.y + ys_[i];
        if (it.header) {
            std::string up = it.label;
            for (auto& ch : up) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            c.text(up, F().tiny, {rect.x + 10, y, rect.w - 20, hh_ - 6}, t.muted, HAlign::Left, VAlign::Bottom, false, true);
            continue;
        }
        bool sel = static_cast<int>(i) == sel_;
        float h = hp_[i];
        bool lit = sel || it.active;
        Color ic = lit ? t.text : mix(t.muted, t.text, h);
        Color tc = lit ? t.text : mix(mix(t.muted, t.text, 0.62), t.text, h);
        RectF ib{rect.x + 10, y + (ih_ - 16) / 2, 16, 16};
        if (it.img) c.image(*it.img, ib, lit || h > 0.5f ? 1.0f : 0.8f, 4);
        else if (it.shape) it.shape(c, ib, ic);
        else if (it.glyph) c.text(it.glyph, F().icon_s, {rect.x + 6, y + 1, 24, ih_}, ic, HAlign::Center, VAlign::Middle);
        float right = rect.r() - 8;
        if (!it.badge.empty()) {
            float bw = std::max(20.0f, gfx::measure(it.badge, F().small).w + 12);
            RectF br{right - bw, y + (ih_ - 20) / 2, bw, 20};
            c.fill_rrect(br, 6, t.card2);
            c.stroke_rrect(br.inset(0.5f), 5.5f, t.line);
            c.text(it.badge, F().small, br, t.muted, HAlign::Center, VAlign::Middle);
            right = br.x - 6;
        }
        c.text(it.label, F().nav, {rect.x + 36, y, std::max(10.0f, right - rect.x - 36), ih_}, tc, HAlign::Left,
               VAlign::Middle, false, true);
    }
}

ScrollView::ScrollView() { body = add<Box>(Box::Col); }

void ScrollView::layout(RectF r) {
    rect = r;
    float w = std::max(10.0f, r.w - right_gap);
    content_h_ = body->measure(w).h;
    body->layout({r.x, r.y, w, std::max(content_h_, r.h)});
    off_ = std::min(off_, max_off());
    target_ = std::min(target_, max_off());
}

void ScrollView::paint(Canvas& c) {
    float top = std::max(0.0f, FRAME_REACH - off_), bot = std::max(0.0f, FRAME_REACH - (max_off() - off_));
    c.push_clip(rect.inset(-FRAME_REACH, -top, -FRAME_REACH, -bot));
    D2D1_MATRIX_3X2_F m;
    c.rt()->GetTransform(&m);
    c.rt()->SetTransform(D2D1::Matrix3x2F::Translation(0, -std::round(off_)) * m);
    paint_kids(c);
    c.rt()->SetTransform(m);
    c.pop_clip();
    paint_thumb(c, {rect.x, rect.y, rect.w + 2, rect.h}, content_h_, off_);
}

Widget* ScrollView::hit(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    return body->hit(x, y + std::round(off_));
}

Widget* ScrollView::frame_at(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    return body->frame_at(x, y + std::round(off_));
}

void ScrollView::scroll_to(float off, bool anim_on) {
    target_ = std::clamp(off, 0.0f, max_off());
    float start = off_, end = target_;
    if (!anim_on) {
        off_ = end;
        invalidate();
        return;
    }
    animate("scroll", 220, [this, start, end](double t) {
        off_ = start + (end - start) * static_cast<float>(t);
        invalidate();
        if (Window* w = window()) w->refresh_hover();
    });
}

void ScrollView::scroll(float delta) {
    if (max_off() <= 0) return;
    scroll_to(target_ - delta / 120 * 80);
}

bool ScrollView::on_wheel(float delta, const MouseEv&) {
    if (max_off() <= 0) return false;
    scroll(delta);
    return true;
}

void Field::set_error(bool on, bool shake) {
    if (on == error_) return;
    error_ = on;
    if (on && shake) shake_it();
    invalidate();
}

SizeF Skeleton::measure_self(float max_w) { return {max_w, rows * (row_h + 8)}; }

void Skeleton::paint(Canvas& c) {
    const Theme& t = T();
    Color block = t.text.with_alpha(t.dark ? 0.06f : 0.07f), hi = t.text.with_alpha(t.dark ? 0.10f : 0.11f);
    auto shapes = [&](Color col) {
        for (int i = 0; i < rows; ++i) {
            RectF r{rect.x, rect.y + i * (row_h + 8), rect.w, row_h};
            float x = r.x + 14, cy = r.cy();
            if (thumb) {
                c.fill_rrect({x, r.y + 10, row_h - 20, row_h - 20}, 9, col);
                x += row_h - 20 + 14;
            }
            float w1 = std::min(220.0f, (r.r() - x) * (0.55f - 0.08f * (i % 3))), w2 = std::min(150.0f, (r.r() - x) * 0.35f);
            c.fill_rrect({x, cy - 11, w1, 9}, 4.5f, col);
            c.fill_rrect({x, cy + 4, w2, 8}, 4, col);
            c.fill_rrect({r.r() - 14 - 84, cy - 14, 84, 28}, 8, col);
        }
    };
    for (int i = 0; i < rows; ++i) paint_glass(c, {rect.x, rect.y + i * (row_h + 8), rect.w, row_h}, 12, Glass::Content);
    shapes(block);
    if (!anim().enabled) return;
    double ph = std::fmod(mono(), 1.6) / 1.6;
    float band = std::max(90.0f, rect.w * 0.22f);
    c.push_band_layer(rect.x - band + static_cast<float>(ph) * (rect.w + 2 * band), band);
    shapes(hi);
    c.pop_layer();
    if (!looping_) {
        looping_ = true;
        loop("skel", [this] {
            if (worth_a_frame()) invalidate();
            return true;
        });
    }
}

bool paint_shimmer(Canvas& c, RectF area, const std::function<void(Color)>& shapes) {
    const Theme& t = T();
    shapes(t.text.with_alpha(t.dark ? 0.06f : 0.07f));
    if (!anim().enabled) return false;
    double ph = std::fmod(mono(), 1.6) / 1.6;
    float band = std::max(90.0f, area.w * 0.22f);
    c.push_band_layer(area.x - band + static_cast<float>(ph) * (area.w + 2 * band), band);
    shapes(t.text.with_alpha(t.dark ? 0.10f : 0.11f));
    c.pop_layer();
    return true;
}

bool has_skeleton(Widget* w) {
    if (!w) return false;
    for (auto& k : w->kids()) {
        if (dynamic_cast<Skeleton*>(k.get()) || has_skeleton(k.get())) return true;
    }
    return false;
}

void reveal_kids(Widget* w) {
    if (!w || !anim().enabled) return;
    int n = 0;
    for (auto& k : w->kids())
        if (k->visible && n++ < 12) {
            k->opacity = 0;
            k->rise = 12;
        }
    w->animate("reveal", 560, [w](double t) {
        double ms = t * 560;
        int i = 0;
        for (auto& k : w->kids()) {
            if (!k->visible) continue;
            double p = std::clamp((ms - i * 50.0) / 260.0, 0.0, 1.0);
            k->opacity = t >= 1 ? 1.0f : static_cast<float>(ease_out(p));
            k->rise = t >= 1 ? 0.0f : 12.0f * static_cast<float>(1 - ease_out(p));
            if (++i >= 12) break;
        }
        w->invalidate();
    });
}

TextArea::TextArea(StrVar* v, float height, size_t mc) : var(v), max_chars(mc), h_(height) {
    ed_.font = F().body;
    ed_.multiline = true;
    ed_.buf = widen(var->get());
    ed_.caret = ed_.anchor = static_cast<int>(ed_.buf.size());
    subs.push_back(var->watch([this] {
        std::wstring w = widen(var->get());
        if (w != ed_.buf) {
            ed_.buf = w;
            ed_.caret = ed_.anchor = std::min(ed_.caret, static_cast<int>(w.size()));
            invalidate();
        }
    }));
}

SizeF TextArea::measure_self(float max_w) { return {max_w, h_}; }

void TextArea::set_error(bool on, bool shake) {
    if (on == error_) return;
    error_ = on;
    if (on && shake) shake_it();
    invalidate();
}

void TextArea::push() {
    if (ed_.buf.size() > max_chars) {
        ed_.buf.resize(max_chars);
        ed_.caret = std::min(ed_.caret, static_cast<int>(max_chars));
        ed_.anchor = std::min(ed_.anchor, static_cast<int>(max_chars));
    }
    if (error_ && !ed_.buf.empty()) set_error(false);
    var->set(narrow(ed_.buf));
    follow_ = true;
}

int TextArea::index_at(float x, float y) {
    RectF in = inner();
    tl_.set(narrow(ed_.buf), ed_.font, in.w, true);
    if (!tl_.get()) return 0;
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    tl_.get()->HitTestPoint(x - in.x, y - in.y + scroll_, &trailing, &inside, &m);
    return static_cast<int>(m.textPosition + (trailing ? m.length : 0));
}

void TextArea::on_down(const MouseEv& e) {
    int i = index_at(e.x, e.y);
    if (e.clicks >= 2) ed_.select_all();
    else {
        ed_.caret = i;
        if (!e.shift) ed_.anchor = i;
    }
    dragging_ = true;
    invalidate();
}

void TextArea::on_drag(const MouseEv& e) {
    if (!dragging_) return;
    ed_.caret = index_at(e.x, e.y);
    follow_ = true;
    invalidate();
}

void TextArea::on_focus(bool on) {
    float start = focus_p_, end = on ? 1.0f : 0.0f;
    animate("fld", 180, [this, start, end](double t) {
        focus_p_ = start + (end - start) * static_cast<float>(t);
        invalidate();
    });
}

bool TextArea::on_key(unsigned vk, bool ctrl, bool shift) {
    if (vk == VK_ESCAPE) {
        if (Window* w = window()) w->set_focus(nullptr);
        return true;
    }
    if (vk == VK_RETURN) {
        ed_.insert(L"\n");
        push();
        invalidate();
        return true;
    }
    if (vk == VK_UP || vk == VK_DOWN) {
        RectF in = inner();
        tl_.set(narrow(ed_.buf), ed_.font, in.w, true);
        if (tl_.get()) {
            FLOAT px = 0, py = 0;
            DWRITE_HIT_TEST_METRICS m{};
            tl_.get()->HitTestTextPosition(static_cast<UINT32>(ed_.caret), FALSE, &px, &py, &m);
            float ny = vk == VK_UP ? py - m.height * 0.5f : py + m.height * 1.5f;
            BOOL tr = FALSE, ins = FALSE;
            tl_.get()->HitTestPoint(px, ny, &tr, &ins, &m);
            ed_.caret = static_cast<int>(m.textPosition + (tr ? m.length : 0));
            if (!shift) ed_.anchor = ed_.caret;
            follow_ = true;
            invalidate();
        }
        return true;
    }
    int r = ed_.key(vk, ctrl, shift);
    if (r == 1) push();
    if (r) {
        follow_ = true;
        invalidate();
    }
    return r != 0;
}

void TextArea::on_char(wchar_t ch) {
    if (GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0) return;
    if (ed_.chr(ch)) {
        push();
        invalidate();
    }
}

bool TextArea::on_wheel(float delta, const MouseEv&) {
    float max = std::max(0.0f, tl_.size().h - inner().h);
    float ns = std::clamp(scroll_ - delta * 40, 0.0f, max);
    if (ns == scroll_) return false;
    scroll_ = ns;
    invalidate();
    return true;
}

void TextArea::caret_into_view() {
    if (!tl_.get()) return;
    FLOAT px = 0, py = 0;
    DWRITE_HIT_TEST_METRICS m{};
    tl_.get()->HitTestTextPosition(static_cast<UINT32>(ed_.caret), FALSE, &px, &py, &m);
    float ih = inner().h;
    if (py < scroll_) scroll_ = py;
    else if (py + m.height > scroll_ + ih) scroll_ = py + m.height - ih;
    scroll_ = std::clamp(scroll_, 0.0f, std::max(0.0f, tl_.size().h - ih));
}

void TextArea::paint(Canvas& c) {
    const Theme& t = T();
    paint_glass(c, rect, 12, Glass::Inset, focus_p_);
    if (error_) c.stroke_rrect(rect.inset(0.5f), 11.5f, DANGER.with_alpha(0.85f), 1.5f);
    else if (t.accent_name != "mono" && focus_p_ > 0) c.stroke_rrect(rect.inset(0.5f), 11.5f, t.accent.with_alpha(focus_p_ * 0.8f));
    RectF in = inner();
    std::string text = narrow(ed_.buf);
    tl_.set(text, ed_.font, in.w, true);
    if (follow_) {
        follow_ = false;
        caret_into_view();
    }
    c.push_clip(in);
    if (ed_.buf.empty() && !placeholder.empty())
        c.text(placeholder, ed_.font, {in.x, in.y, in.w, in.h}, t.faint, HAlign::Left, VAlign::Top, true);
    if (tl_.get()) {
        if (ed_.has_sel() && focused()) {
            UINT32 a = static_cast<UINT32>(std::min(ed_.caret, ed_.anchor)), b = static_cast<UINT32>(std::max(ed_.caret, ed_.anchor));
            UINT32 n = 0;
            tl_.get()->HitTestTextRange(a, b - a, 0, 0, nullptr, 0, &n);
            std::vector<DWRITE_HIT_TEST_METRICS> ms(n);
            if (n && SUCCEEDED(tl_.get()->HitTestTextRange(a, b - a, 0, 0, ms.data(), n, &n)))
                for (auto& m : ms)
                    c.fill_rect({in.x + m.left, in.y + m.top - scroll_, std::max(3.0f, m.width), m.height}, t.accent.with_alpha(0.35f));
        }
        c.layout(tl_, in.x, in.y - scroll_, t.text);
        if (focused()) {
            FLOAT px = 0, py = 0;
            DWRITE_HIT_TEST_METRICS m{};
            tl_.get()->HitTestTextPosition(static_cast<UINT32>(ed_.caret), FALSE, &px, &py, &m);
            float lh = m.height > 0 ? m.height : ed_.font.size * 1.3f;
            c.fill_rect({in.x + px, in.y + py - scroll_, 1.5f, lh}, t.text);
        }
    }
    c.pop_clip();
    if (ed_.buf.size() > max_chars * 8 / 10)
        c.text(std::to_string(ed_.buf.size()) + " / " + std::to_string(max_chars), F().tiny, {rect.x, rect.b() - 18, rect.w - 12, 14},
               ed_.buf.size() >= max_chars ? DANGER : t.muted, HAlign::Right, VAlign::Middle);
}

}
