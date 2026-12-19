#include "ui/widget.h"

#include <algorithm>
#include <cmath>

#include "core/timeutil.h"
#include "ui/window.h"

namespace ly::ui {

static int g_layout_gen = 0;
void bump_layout_gen() { ++g_layout_gen; }

Widget::~Widget() {
    for (auto& k : anim_keys_) anim().cancel(k);
    Window::forget(this);
}

Widget* Widget::adopt(std::unique_ptr<Widget> w) { return insert(kids_.size(), std::move(w)); }

Widget* Widget::insert(size_t index, std::unique_ptr<Widget> w) {
    w->parent_ = this;
    Widget* raw = w.get();
    kids_.insert(kids_.begin() + static_cast<std::ptrdiff_t>(std::min(index, kids_.size())), std::move(w));
    relayout();
    return raw;
}

std::unique_ptr<Widget> Widget::detach(Widget* w) {
    for (auto it = kids_.begin(); it != kids_.end(); ++it) {
        if (it->get() == w) {
            auto p = std::move(*it);
            kids_.erase(it);
            p->parent_ = nullptr;
            relayout();
            return p;
        }
    }
    return nullptr;
}

void Widget::clear() {
    auto old = std::move(kids_);
    kids_.clear();
    old.clear();
    relayout();
}

Window* Widget::window() const {
    const Widget* w = this;
    while (w->parent_) w = w->parent_;
    return w->win_;
}

SizeF Widget::measure(float max_w) {
    if (!visible) return {0, 0};
    if (cache_gen_ == g_layout_gen && cache_w_ == max_w) return cache_size_;
    float w = fixed_w >= 0 ? fixed_w : max_w;
    SizeF s = measure_self(w);
    if (fixed_w >= 0) s.w = fixed_w;
    if (fixed_h >= 0) s.h = fixed_h;
    s.h = std::max(s.h, min_h);
    cache_gen_ = g_layout_gen;
    cache_w_ = max_w;
    cache_size_ = s;
    return s;
}

SizeF Widget::measure_self(float) { return {0, 0}; }

void Widget::layout(RectF r) {
    rect = r;
    for (auto& k : kids_)
        if (k->visible) k->layout(r);
}

void Widget::paint(Canvas& c) { paint_kids(c); }

void Widget::paint_kids(Canvas& c) {
    for (auto& k : kids_) {
        if (!k->visible || k->opacity <= 0.003f) continue;
        RectF shown = k->rise != 0 || k->shake != 0 ? k->rect.moved(k->shake, k->rise) : k->rect;
        if (!c.visible(shown) && !c.visible(k->rect)) continue;
        D2D1_MATRIX_3X2_F old{};
        bool moved = k->rise != 0 || k->shake != 0;
        if (moved) {
            c.rt()->GetTransform(&old);
            c.rt()->SetTransform(D2D1::Matrix3x2F::Translation(k->shake, k->rise) * old);
        }
        if (k->opacity < 0.997f) {
            c.push_layer(k->rect.inset(-FRAME_REACH), 0, k->opacity);
            k->paint(c);
            c.pop_layer();
        } else {
            k->paint(c);
        }
        if (moved) c.rt()->SetTransform(old);
    }
}

Widget* Widget::hit(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    float dy = scroll_dy();
    for (auto it = kids_.rbegin(); it != kids_.rend(); ++it)
        if (Widget* h = (*it)->hit(x, y + dy)) return h;
    return wants_mouse() ? this : nullptr;
}

Widget* Widget::frame_at(float x, float y) {
    if (!visible || !rect.contains(x, y)) return nullptr;
    float dy = scroll_dy();
    for (auto it = kids_.rbegin(); it != kids_.rend(); ++it)
        if (Widget* h = (*it)->frame_at(x, y + dy)) return h;
    return is_frame() ? this : nullptr;
}

void Widget::light_frame(bool on) {
    float a = light_, b = on ? 1.0f : 0.0f;
    animate("light", on ? 200 : 280, [this, a, b](double t) {
        light_ = a + (b - a) * static_cast<float>(t);
        invalidate();
    });
}

void Widget::move_light(float x, float y) {
    light_x_ = x;
    light_y_ = y;
    invalidate();
}

void Widget::paint_light(Canvas& c, float radius) {
    if (light_ <= 0.01f) return;
    const Theme& t = T();
    float reach = std::clamp(std::max(rect.w, rect.h) * 0.7f, 160.0f, 420.0f);
    c.fill_rrect(rect, radius, t.text.with_alpha(0.022f * light_));
    c.glow_rrect(rect, radius, light_x_, light_y_, reach, t.text.with_alpha(0.085f * light_));
    c.stroke_rrect(rect.inset(0.5f), std::max(0.0f, radius - 0.5f), t.text.with_alpha(0.24f * light_), 1);
    paint_brackets(c, snap_px(c, rect), bracket_color().with_alpha(0.95f * light_), 4 + 5 * (1 - light_), 11, 1.6f);
}

float Widget::space_dy() const {
    float d = 0;
    for (Widget* p = parent_; p; p = p->parent_) d += p->scroll_dy();
    return d;
}

bool Widget::hovered() const {
    Window* w = window();
    return w && w->hover() == this;
}

bool Widget::focused() const {
    Window* w = window();
    return w && w->focus_widget() == this;
}

void Widget::focus() {
    if (Window* w = window()) w->set_focus(this);
}

void Widget::invalidate() {
    if (Window* w = window()) w->invalidate_rect(rect.moved(0, -space_dy()));
}

void Widget::relayout() {
    bump_layout_gen();
    if (Window* w = window()) w->relayout();
}

void Widget::loop(const char* kind, std::function<bool()> fn) {
    std::string k = akey(kind, this);
    if (std::find(anim_keys_.begin(), anim_keys_.end(), k) == anim_keys_.end()) anim_keys_.push_back(k);
    anim().every_frame(k, std::move(fn));
}

bool Widget::worth_a_frame() {
    Window* w = window();
    if (!w || !IsWindowVisible(w->hwnd()) || IsIconic(w->hwnd())) return false;
    double now = mono();
    if (now - last_frame_ < 0.028) return false;
    last_frame_ = now;
    return true;
}

void Widget::shake_it() {
    if (!anim().enabled) return;
    animate("shake", 460, [this](double t) {
        shake = t >= 1 ? 0.0f : static_cast<float>(std::sin(t * 3.14159265 * 6) * 7 * (1 - t));
        invalidate();
    });
}

void Widget::animate(const char* kind, int ms, Anim::Fn fn, Anim::Done done) {
    std::string k = akey(kind, this);
    if (std::find(anim_keys_.begin(), anim_keys_.end(), k) == anim_keys_.end()) anim_keys_.push_back(k);
    anim().run(k, ms, std::move(fn), std::move(done));
}

static Align eff(const Widget* k, Align cross) { return k->align == Align::Auto ? cross : k->align; }

SizeF Box::measure_self(float max_w) {
    float inner = std::max(0.0f, max_w - pad.l - pad.r);
    float w = 0, h = 0;
    int n = 0;
    if (dir == Col) {
        for (auto& k : kids_) {
            if (!k->visible) continue;
            float avail = std::max(0.0f, inner - k->margin.l - k->margin.r);
            SizeF s = k->measure(avail);
            w = std::max(w, s.w + k->margin.l + k->margin.r);
            h += s.h + k->margin.t + k->margin.b;
            ++n;
        }
        if (n > 1) h += gap * (n - 1);
    } else {
        float fixed = 0, flex_total = 0;
        for (auto& k : kids_) {
            if (!k->visible) continue;
            ++n;
            if (k->flex > 0) {
                flex_total += k->flex;
                fixed += k->margin.l + k->margin.r;
                continue;
            }
            SizeF s = k->measure(std::max(0.0f, inner - fixed - k->margin.l - k->margin.r));
            fixed += s.w + k->margin.l + k->margin.r;
            h = std::max(h, s.h + k->margin.t + k->margin.b);
        }
        if (n > 1) fixed += gap * (n - 1);
        w = fixed;
        float spare = std::max(0.0f, inner - fixed);
        for (auto& k : kids_) {
            if (!k->visible || k->flex <= 0) continue;
            SizeF s = k->measure(spare * k->flex / flex_total);
            w += s.w;
            h = std::max(h, s.h + k->margin.t + k->margin.b);
        }
    }
    return {std::min(max_w, w + pad.l + pad.r), h + pad.t + pad.b};
}

void Box::layout(RectF r) {
    rect = r;
    RectF in = r.inset(pad.l, pad.t, pad.r, pad.b);
    if (dir == Col) {
        float total = 0, flex_total = 0;
        int n = 0;
        for (auto& k : kids_) {
            if (!k->visible) continue;
            ++n;
            float avail = std::max(0.0f, in.w - k->margin.l - k->margin.r);
            total += k->measure(avail).h + k->margin.t + k->margin.b;
            flex_total += k->flex;
        }
        if (n > 1) total += gap * (n - 1);
        float spare = std::max(0.0f, in.h - total);
        float y = in.y;
        for (auto& k : kids_) {
            if (!k->visible) continue;
            float avail = std::max(0.0f, in.w - k->margin.l - k->margin.r);
            SizeF s = k->measure(avail);
            float h = s.h + (flex_total > 0 && k->flex > 0 ? spare * k->flex / flex_total : 0);
            Align a = eff(k.get(), cross);
            float w = (a == Align::Fill && k->fixed_w < 0) ? avail : std::min(s.w, avail);
            float x = in.x + k->margin.l;
            if (a == Align::Center) x += (avail - w) / 2;
            else if (a == Align::End) x += avail - w;
            y += k->margin.t;
            k->layout({x, y, w, h});
            y += h + k->margin.b + gap;
        }
    } else {
        float fixed = 0, flex_total = 0;
        int n = 0;
        for (auto& k : kids_) {
            if (!k->visible) continue;
            ++n;
            fixed += k->margin.l + k->margin.r;
            if (k->flex > 0) flex_total += k->flex;
            else fixed += k->measure(std::max(0.0f, in.w - fixed)).w;
        }
        if (n > 1) fixed += gap * (n - 1);
        float spare = std::max(0.0f, in.w - fixed);
        float x = in.x;
        for (auto& k : kids_) {
            if (!k->visible) continue;
            float w;
            SizeF s;
            if (k->flex > 0) {
                w = spare * k->flex / flex_total;
                s = k->measure(w);
            } else {
                s = k->measure(std::max(0.0f, in.r() - x - k->margin.l - k->margin.r));
                w = s.w;
            }
            float availh = std::max(0.0f, in.h - k->margin.t - k->margin.b);
            Align a = eff(k.get(), cross);
            float h = (a == Align::Fill && k->fixed_h < 0) ? availh : std::min(s.h, std::max(availh, s.h));
            float y = in.y + k->margin.t;
            if (a == Align::Center) y += (availh - h) / 2;
            else if (a == Align::End) y += availh - h;
            x += k->margin.l;
            k->layout({x, y, w, h});
            x += w + k->margin.r + gap;
        }
    }
}

void Box::paint(Canvas& c) {
    if (bg && !bg->fn && (bg->role == &Theme::card || bg->role == &Theme::card2)) {
        paint_glass(c, rect, radius, Glass::Content, bg->role == &Theme::card2 ? 0.6f : 0.0f);
    } else {
        if (bg) c.fill_rrect(rect, radius, bg->get());
        if (border) c.stroke_rrect(rect.inset(0.5f), std::max(0.0f, radius - 0.5f), border->get(), 1.0f);
    }
    paint_light(c, radius);
    if (clip) c.push_layer(rect, radius);
    paint_kids(c);
    if (clip) c.pop_layer();
}

Widget* Box::hit(float x, float y) { return Widget::hit(x, y); }

static bool ends_working(const std::string& s) {
    return (s.size() >= 3 && s.compare(s.size() - 3, 3, "\xE2\x80\xA6") == 0) ||
           (s.size() >= 3 && s.compare(s.size() - 3, 3, "...") == 0);
}

void Label::set_text(const std::string& t) {
    if (t == text_) return;
    if (states && t == "Error" && text_ != "Error") shake_it();
    text_ = t;
    relayout();
}

SizeF Label::measure_self(float max_w) {
    float mw = max_width > 0 ? std::min(max_w, max_width) : max_w;
    if (text_.empty()) {
        auto s = gfx::measure("Ag", font);
        return {0, s.h};
    }
    if (wrap) {
        tl_.set(text_, font, mw, true, halign, false);
        SizeF s = tl_.size();
        return {std::min(std::ceil(s.w), mw), std::ceil(s.h)};
    }
    SizeF s = gfx::measure(text_, font);
    return {std::min(std::ceil(s.w), max_w), std::ceil(s.h)};
}

void Label::paint(Canvas& c) {
    if (text_.empty()) return;
    tl_.set(text_, font, rect.w, wrap, halign, !wrap && ellipsis);
    SizeF s = tl_.size();
    float y = rect.y;
    if (valign == VAlign::Middle) y += (rect.h - s.h) / 2;
    else if (valign == VAlign::Bottom) y += rect.h - s.h;
    Color col = color.get();
    if (states && text_ == "Error") col = DANGER;
    bool shim = shimmer || (states && ends_working(text_));
    if (!shim || !anim().enabled) {
        c.layout(tl_, rect.x, y, col);
        return;
    }
    c.layout(tl_, rect.x, y, col.with_alpha(col.a * 0.45f));
    double ph = std::fmod(mono(), 1.8) / 1.4;
    float band = std::max(28.0f, s.w * 0.35f);
    float cx = rect.x - band + static_cast<float>(std::min(ph, 1.0)) * (s.w + band * 2);
    c.push_band_layer(cx, band);
    c.layout(tl_, rect.x, y, col);
    c.pop_layer();
    if (!looping_) {
        looping_ = true;
        loop("shimmer", [this] {
            if (!(shimmer || (states && ends_working(text_))) || !anim().enabled) {
                looping_ = false;
                invalidate();
                return false;
            }
            if (worth_a_frame()) invalidate();
            return true;
        });
    }
}

void Picture::paint(Canvas& c) {
    float r = std::min(radius, rect.w / 2);
    if (img) {
        c.image(*img, rect, 1.0f, r);
    } else {
        c.fill_rrect(rect, r, ph_bg.get());
        if (!placeholder.empty())
            c.text(placeholder, F().tiny, rect, T().muted, HAlign::Center, VAlign::Middle);
    }
}

void paint_tile(Canvas& c, RectF r, const char* glyph, Color color, float radius_k) {
    (void)color;
    float rad = std::min(r.w * radius_k, 9.0f);
    c.fill_rrect(r, rad, T().card2);
    c.stroke_rrect(r.inset(0.5f, 0.5f, 0.5f, 0.5f), rad, T().line, 1);
    if (glyph && *glyph) {
        gfx::Font f{gfx::icon_family(), r.w * 0.44f, 400};
        c.text(glyph, f, r.moved(0, 0.5f), T().muted, HAlign::Center, VAlign::Middle);
    }
}

void paint_thumb(Canvas& c, RectF view, float content_h, float offset) {
    if (content_h <= view.h || view.h <= 2) return;
    float w = 4;
    float th = std::max(24.0f, view.h * view.h / content_h);
    float y = view.y + (view.h - th) * (offset / std::max(1.0f, content_h - view.h));
    c.fill_rrect({view.r() - w - 2, y, w, th}, w / 2, T().faint);
}

}
