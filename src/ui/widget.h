#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "gfx/color.h"
#include "gfx/d2d.h"
#include "gfx/image.h"
#include "ui/anim.h"
#include "ui/theme.h"
#include "ui/var.h"

namespace ly::ui {

using gfx::Canvas;
using gfx::HAlign;
using gfx::RectF;
using gfx::SizeF;
using gfx::VAlign;

class Window;

struct Ink {
    Color Theme::*role = nullptr;
    Color fixed{};
    std::function<Color()> fn;
    Ink() : role(&Theme::text) {}
    Ink(Color Theme::*r) : role(r) {}
    Ink(Color c) : fixed(c) {}
    Ink(std::function<Color()> f) : fn(std::move(f)) {}
    Color get() const { return fn ? fn() : role ? T().*role : fixed; }
};

struct Pad {
    float l = 0, t = 0, r = 0, b = 0;
    Pad() = default;
    Pad(float all) : l(all), t(all), r(all), b(all) {}
    Pad(float x, float y) : l(x), t(y), r(x), b(y) {}
    Pad(float l_, float t_, float r_, float b_) : l(l_), t(t_), r(r_), b(b_) {}
};

enum class Cursor { Arrow, Hand, IBeam, Move, SizeWE };
enum class Align { Auto, Fill, Start, Center, End };

struct MouseEv {
    float x = 0, y = 0;
    int clicks = 1;
    bool shift = false, ctrl = false;
    int button = 0;
};

constexpr float FRAME_REACH = 12;

class Widget {
public:
    Widget() = default;
    virtual ~Widget();
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;

    template <class W, class... A>
    W* add(A&&... a) {
        auto p = std::make_unique<W>(std::forward<A>(a)...);
        W* raw = p.get();
        adopt(std::move(p));
        return raw;
    }
    Widget* adopt(std::unique_ptr<Widget> w);
    Widget* insert(size_t index, std::unique_ptr<Widget> w);
    std::unique_ptr<Widget> detach(Widget* w);
    void clear();
    void remove(Widget* w) { detach(w); }
    Widget* parent() const { return parent_; }
    const std::vector<std::unique_ptr<Widget>>& kids() const { return kids_; }
    Window* window() const;
    bool attached() const { return window() != nullptr; }

    float fixed_w = -1, fixed_h = -1;
    float min_h = 0;
    Pad margin;
    Align align = Align::Auto;
    float flex = 0;
    bool visible = true;

    SizeF measure(float max_w);
    virtual SizeF measure_self(float max_w);
    virtual void layout(RectF r);
    RectF rect;

    virtual void paint(Canvas& c);
    void paint_kids(Canvas& c);
    float opacity = 1.0f;
    float rise = 0.0f;
    float shake = 0.0f;
    void shake_it();

    virtual Widget* hit(float x, float y);
    virtual Widget* frame_at(float x, float y);
    virtual bool is_frame() const { return false; }
    void light_frame(bool on);
    void move_light(float x, float y);
    virtual bool wants_mouse() const { return false; }
    virtual Cursor cursor() const { return Cursor::Arrow; }
    virtual void on_enter() {}
    virtual void on_leave() {}
    virtual void on_move(const MouseEv&) {}
    virtual void on_down(const MouseEv&) {}
    virtual void on_up(const MouseEv&, bool inside) {}
    virtual void on_drag(const MouseEv&) {}
    virtual bool on_wheel(float delta, const MouseEv&) { return false; }
    virtual bool focusable() const { return false; }
    virtual void on_focus(bool) {}
    virtual bool on_key(unsigned vk, bool ctrl, bool shift) { return false; }
    virtual void on_char(wchar_t ch) {}
    virtual float scroll_dy() const { return 0; }
    float space_dy() const;

    bool hovered() const;
    bool focused() const;
    void focus();

    void invalidate();
    void relayout();

    std::vector<Sub> subs;
    void animate(const char* kind, int ms, Anim::Fn fn, Anim::Done done = nullptr);
    std::string akey_of(const char* kind) const { return akey(kind, this); }
    void loop(const char* kind, std::function<bool()> fn);
    bool worth_a_frame();
    std::string tag;

protected:
    std::vector<std::unique_ptr<Widget>> kids_;
    Widget* parent_ = nullptr;
    Window* win_ = nullptr;
    friend class Window;
    float light_ = 0, light_x_ = 0, light_y_ = 0;
    void paint_light(Canvas& c, float radius);
    float cache_w_ = -1;
    SizeF cache_size_;
    int cache_gen_ = -1;
    std::vector<std::string> anim_keys_;
    double last_frame_ = 0;
};

void bump_layout_gen();

class Box : public Widget {
public:
    enum Dir { Col, Row };
    explicit Box(Dir d = Col, float gap = 0) : dir(d), gap(gap), cross(d == Row ? Align::Center : Align::Fill) {}
    Dir dir;
    float gap;
    Pad pad;
    Align cross;
    std::optional<Ink> bg;
    std::optional<Ink> border;
    float radius = 0;
    bool clip = false;

    SizeF measure_self(float max_w) override;
    void layout(RectF r) override;
    void paint(Canvas& c) override;
    Widget* hit(float x, float y) override;
};

inline Box* col(Widget* parent, float gap = 0) { return parent->add<Box>(Box::Col, gap); }
inline Box* row(Widget* parent, float gap = 0) { return parent->add<Box>(Box::Row, gap); }

class Card : public Box {
public:
    explicit Card(float pad_ = 20, Color Theme::*kind = &Theme::card, float radius_ = 14, bool border_ = true) {
        pad = Pad(pad_);
        bg = Ink(kind);
        if (border_) border = Ink(&Theme::line);
        radius = radius_;
    }
    bool is_frame() const override { return radius > 0 && border.has_value(); }
};

class Label : public Widget {
public:
    Label(std::string text, gfx::Font font, Ink color = Ink(&Theme::text), bool wrap = false)
        : font(std::move(font)), color(std::move(color)), wrap(wrap), text_(std::move(text)) {}
    gfx::Font font;
    Ink color;
    bool wrap;
    bool ellipsis = true;
    HAlign halign = HAlign::Left;
    VAlign valign = VAlign::Middle;
    float max_width = -1;
    std::function<void()> on_click;
    Cursor cur = Cursor::Arrow;
    bool states = false;
    bool shimmer = false;

    void set_text(const std::string& t);
    const std::string& text() const { return text_; }
    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return on_click != nullptr; }
    Cursor cursor() const override { return on_click ? Cursor::Hand : cur; }
    void on_up(const MouseEv&, bool inside) override {
        if (inside && on_click) on_click();
    }

private:
    bool looping_ = false;
    std::string text_;
    gfx::TextLayout tl_;
};

class Spacer : public Widget {
public:
    Spacer(float w, float h) {
        fixed_w = w;
        fixed_h = h;
    }
};

class Separator : public Widget {
public:
    explicit Separator(bool vertical = false, Ink color = Ink(&Theme::line)) : vertical(vertical), color(color) {
        if (vertical) fixed_w = 1;
        else fixed_h = 1;
    }
    bool vertical;
    Ink color;
    void paint(Canvas& c) override { c.fill_rect(rect, color.get()); }
};

class Painter : public Widget {
public:
    Painter(float w, float h, std::function<void(Canvas&, RectF)> fn) : fn(std::move(fn)) {
        fixed_w = w;
        fixed_h = h;
    }
    std::function<void(Canvas&, RectF)> fn;
    std::function<void(const MouseEv&)> click;
    Cursor cur = Cursor::Hand;
    void paint(Canvas& c) override {
        if (fn) fn(c, rect);
    }
    bool wants_mouse() const override { return click != nullptr; }
    Cursor cursor() const override { return click ? cur : Cursor::Arrow; }
    void on_up(const MouseEv& e, bool inside) override {
        if (inside && click) click(e);
    }
};

class Picture : public Widget {
public:
    Picture(float size, float radius) : radius(radius) {
        fixed_w = size;
        fixed_h = size;
    }
    gfx::Image::Ptr img;
    float radius;
    std::string placeholder;
    Ink ph_bg = Ink(&Theme::card2);
    void set(gfx::Image::Ptr i) {
        img = std::move(i);
        invalidate();
    }
    void paint(Canvas& c) override;
};

void paint_tile(Canvas& c, RectF r, const char* glyph, Color color, float radius_k = 0.3f);
void paint_thumb(Canvas& c, RectF view, float content_h, float offset);

}
