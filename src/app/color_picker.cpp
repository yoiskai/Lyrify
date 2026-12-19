#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/app.h"
#include "core/text.h"

namespace ly::app {

namespace {

struct Hsv {
    double h = 0, s = 0, v = 0;
};

Color from_hsv(const Hsv& x) {
    double h = std::fmod(x.h, 1.0) * 6, s = x.s, v = x.v;
    int i = static_cast<int>(std::floor(h)) % 6;
    double f = h - std::floor(h), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    double r = 0, g = 0, b = 0;
    switch (i) {
        case 0: r = v, g = t, b = p; break;
        case 1: r = q, g = v, b = p; break;
        case 2: r = p, g = v, b = t; break;
        case 3: r = p, g = q, b = v; break;
        case 4: r = t, g = p, b = v; break;
        default: r = v, g = p, b = q; break;
    }
    return {static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), 1};
}

Hsv to_hsv(Color c, double keep_h) {
    double mx = std::max({c.r, c.g, c.b}), mn = std::min({c.r, c.g, c.b}), d = mx - mn;
    Hsv o;
    o.v = mx;
    o.s = mx > 0 ? d / mx : 0;
    if (d <= 1e-6) o.h = keep_h;
    else if (mx == c.r) o.h = std::fmod((c.g - c.b) / d / 6 + 1, 1.0);
    else if (mx == c.g) o.h = ((c.b - c.r) / d + 2) / 6;
    else o.h = ((c.r - c.g) / d + 4) / 6;
    return o;
}

int byte(float f) { return std::clamp(static_cast<int>(std::lround(f * 255)), 0, 255); }

std::string hex_of(Color c) {
    char b[8];
    std::snprintf(b, sizeof b, "#%02x%02x%02x", byte(c.r), byte(c.g), byte(c.b));
    return b;
}

bool parse_hex(std::string s, Color& out) {
    s = trim(s);
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() == 3) s = {s[0], s[0], s[1], s[1], s[2], s[2]};
    if (s.size() != 6) return false;
    for (char ch : s)
        if (!std::isxdigit(static_cast<unsigned char>(ch))) return false;
    out = Color::hex(s);
    return true;
}

class SvPad : public Widget {
public:
    SvPad(Hsv* x, std::function<void()> changed) : x_(x), changed_(std::move(changed)) { fixed_h = 156; }
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_down(const MouseEv& e) override { pick(e); }
    void on_drag(const MouseEv& e) override { pick(e); }
    void paint(Canvas& c) override {
        RectF r = rect;
        c.push_layer(r, 10);
        c.fill_rect(r, from_hsv({x_->h, 1, 1}));
        c.hgradient_rrect(r, 0, Color{1, 1, 1, 1}, Color{1, 1, 1, 0});
        c.vgradient_rect(r, Color{0, 0, 0, 0}, Color{0, 0, 0, 1});
        c.pop_layer();
        c.stroke_rrect(r.inset(0.5f), 10, T().line);
        float px = r.x + static_cast<float>(x_->s) * r.w, py = r.y + static_cast<float>(1 - x_->v) * r.h;
        c.stroke_ellipse(px, py, 7, 7, Color{0, 0, 0, 0.5f}, 3);
        c.stroke_ellipse(px, py, 7, 7, Color{1, 1, 1, 1}, 2);
    }

private:
    Hsv* x_;
    std::function<void()> changed_;
    void pick(const MouseEv& e) {
        x_->s = std::clamp((e.x - rect.x) / rect.w, 0.0f, 1.0f);
        x_->v = 1 - std::clamp((e.y - rect.y) / rect.h, 0.0f, 1.0f);
        changed_();
    }
};

class HueBar : public Widget {
public:
    HueBar(Hsv* x, std::function<void()> changed) : x_(x), changed_(std::move(changed)) { fixed_h = 14; }
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_down(const MouseEv& e) override { pick(e); }
    void on_drag(const MouseEv& e) override { pick(e); }
    void paint(Canvas& c) override {
        RectF r = rect;
        c.push_layer(r, r.h / 2);
        int n = std::max(1, static_cast<int>(r.w / 2));
        for (int i = 0; i < n; ++i) {
            float x0 = r.x + r.w * i / n, x1 = r.x + r.w * (i + 1) / n;
            c.fill_rect({x0, r.y, x1 - x0 + 0.6f, r.h}, from_hsv({static_cast<double>(i) / n, 1, 1}));
        }
        c.pop_layer();
        float px = r.x + static_cast<float>(x_->h) * r.w;
        c.fill_ellipse(px, r.cy(), 9, 9, Color{1, 1, 1, 1});
        c.fill_ellipse(px, r.cy(), 6, 6, from_hsv({x_->h, 1, 1}));
        c.stroke_ellipse(px, r.cy(), 9, 9, Color{0, 0, 0, 0.35f}, 1);
    }

private:
    Hsv* x_;
    std::function<void()> changed_;
    void pick(const MouseEv& e) {
        x_->h = std::clamp((e.x - rect.x) / rect.w, 0.0f, 0.9999f);
        changed_();
    }
};

const char* READY[] = {"#ef4444", "#f97316", "#f59e0b", "#84cc16", "#22c55e", "#06b6d4",
                       "#3b82f6", "#8b5cf6", "#d946ef", "#ec4899", "#ffffff", "#71717a"};

}

class ColorPicker : public Widget {
public:
    ColorPicker(App& a, RectF anchor, const std::string& start, std::function<void(const std::string&)> live)
        : app_(a), anchor_(anchor), start_(start), live_(std::move(live)) {
        Color c{};
        if (!parse_hex(start, c)) c = T().accent;
        x_ = to_hsv(c, 0);
        panel_ = add<Card>(16, &Theme::side, 14);
        panel_->gap = 10;
        Box* head = ui::row(panel_, 8);
        a.label(head, "Pick a color", F().bodyb)->flex = 1;
        head->add<IconButton>(glyph::CLOSE, [this] { app_.post([this] { cancel(); }); }, Button::Ghost, 26);
        panel_->add<SvPad>(&x_, [this] { from_pad(); });
        panel_->add<HueBar>(&x_, [this] { from_pad(); });
        Box* vals = ui::row(panel_, 8);
        vals->cross = Align::End;
        vals->margin.t = 4;
        vals->add<Painter>(38, 38, [this](Canvas& cv, RectF r) {
            cv.fill_rrect(r, 10, from_hsv(x_));
            cv.stroke_rrect(r.inset(0.5f), 10, T().line);
        })->cur = Cursor::Arrow;
        auto field = [&](const char* name, StrVar* var, float w) {
            Box* col = vals->add<Box>(Box::Col, 3);
            a.label(col, name, F().tiny, Ink(&Theme::faint));
            auto* f = col->add<Field>(var, false, w, HAlign::Left);
            f->box_h = 38;
            f->box_r = 10;
            subs.push_back(var->watch([this, var] { typed(var); }));
        };
        field("HEX", &hex_, 96);
        field("R", &r_, 50);
        field("G", &g_, 50);
        field("B", &b_, 50);
        Box* ready = ui::row(panel_, 8);
        ready->margin.t = 2;
        for (const char* h : READY) {
            std::string hs = h;
            auto* p = ready->add<Painter>(18, 18, [hs](Canvas& cv, RectF r) {
                cv.fill_ellipse(r.cx(), r.cy(), r.w / 2, r.h / 2, Color::hex(hs));
                cv.stroke_ellipse(r.cx(), r.cy(), r.w / 2 - 0.5f, r.h / 2 - 0.5f, Color{1, 1, 1, 0.2f});
            });
            p->click = [this, hs](const MouseEv&) {
                app_.post([this, hs] {
                    Color c = Color::hex(hs);
                    x_ = to_hsv(c, x_.h);
                    from_pad();
                });
            };
        }
        Box* btns = ui::row(panel_, 8);
        btns->margin.t = 4;
        btns->add<Spacer>(0, 0)->flex = 1;
        btns->add<Button>("Cancel", [this] { app_.post([this] { cancel(); }); }, Button::Ghost, nullptr, 34);
        btns->add<Button>("Done", [this] { app_.post([this] { close(); }); }, Button::Primary, nullptr, 34, 90);
        fill_fields();
    }
    ~ColorPicker() override { *alive_ = false; }

    void start() {
        animate("cp", 160, [this](double t) {
            t_ = static_cast<float>(t);
            invalidate();
        });
    }

    void layout(RectF r) override {
        rect = r;
        float w = std::min(364.0f, r.w - 16);
        float h = panel_->measure(w).h;
        float x = std::clamp(anchor_.cx() - w / 2, r.x + 8, std::max(r.x + 8, r.r() - w - 8));
        float y = anchor_.b() + 8;
        if (y + h > r.b() - 8) y = anchor_.y - h - 8;
        y = std::clamp(y, r.y + 8, std::max(r.y + 8, r.b() - h - 8));
        panel_->layout({x, y, w, h});
    }
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    void on_up(const MouseEv& e, bool) override {
        if (!panel_->rect.contains(e.x, e.y)) close();
    }
    bool on_key(unsigned vk, bool, bool) override {
        if (vk == VK_ESCAPE) cancel();
        else if (vk == VK_RETURN) close();
        return true;
    }
    void paint(Canvas& c) override {
        float k = static_cast<float>(ease_out(t_));
        if (k <= 0.01f) return;
        RectF p = panel_->rect;
        c.push_layer(p.inset(-30), 0, k);
        c.fill_rrect(p.moved(0, 10).inset(-4), 18, Color::hex("#000000").with_alpha(T().dark ? 0.5f : 0.12f));
        paint_kids(c);
        c.pop_layer();
    }

private:
    App& app_;
    RectF anchor_;
    std::string start_;
    std::function<void(const std::string&)> live_;
    Hsv x_;
    Card* panel_ = nullptr;
    StrVar hex_, r_, g_, b_;
    bool syncing_ = false, closing_ = false;
    float t_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    std::string last_;

    void fill_fields() {
        Color c = from_hsv(x_);
        syncing_ = true;
        hex_.set(hex_of(c));
        r_.set(std::to_string(byte(c.r)));
        g_.set(std::to_string(byte(c.g)));
        b_.set(std::to_string(byte(c.b)));
        syncing_ = false;
    }

    void apply() {
        std::string h = hex_of(from_hsv(x_));
        invalidate();
        if (h == last_) return;
        last_ = h;
        auto alive = alive_;
        app_.after(1, [this, alive, h] {
            if (*alive && h == last_ && live_) live_(h);
        });
    }

    void from_pad() {
        fill_fields();
        apply();
    }

    void typed(StrVar* var) {
        if (syncing_) return;
        Color c{};
        if (var == &hex_) {
            if (!parse_hex(hex_.get(), c)) return;
        } else {
            auto num = [](StrVar& v, int& out) {
                std::string s = trim(v.get());
                if (s.empty() || s.size() > 3 || !std::all_of(s.begin(), s.end(), ::isdigit)) return false;
                out = std::min(255, std::stoi(s));
                return true;
            };
            int r = 0, g = 0, b = 0;
            if (!num(r_, r) || !num(g_, g) || !num(b_, b)) return;
            c = Color::rgb(r, g, b);
        }
        x_ = to_hsv(c, x_.h);
        syncing_ = true;
        Color n = from_hsv(x_);
        if (var != &hex_) hex_.set(hex_of(n));
        if (var == &hex_) {
            r_.set(std::to_string(byte(n.r)));
            g_.set(std::to_string(byte(n.g)));
            b_.set(std::to_string(byte(n.b)));
        }
        syncing_ = false;
        apply();
    }

    void close() {
        if (closing_) return;
        closing_ = true;
        *alive_ = false;
        std::string h = hex_of(from_hsv(x_));
        if (h != last_ && live_ && h != start_) live_(h);
        App* a = &app_;
        float from = t_;
        animate("cp", 110, [this, from](double t) {
            t_ = from * static_cast<float>(1 - t);
            invalidate();
        }, [a] { a->after(1, [a] { a->remove_cover(); }); });
    }

    void cancel() {
        if (closing_) return;
        last_ = start_;
        x_ = to_hsv(Color::hex(start_.empty() ? std::string("#000000") : start_), x_.h);
        if (live_) live_(start_);
        live_ = nullptr;
        close();
    }
};

void App::pick_color(RectF anchor, const std::string& start, std::function<void(const std::string&)> live) {
    auto p = std::make_unique<ColorPicker>(*this, anchor, start, std::move(live));
    ColorPicker* raw = p.get();
    set_cover(std::move(p));
    raw->start();
    raw->focus();
}

}
