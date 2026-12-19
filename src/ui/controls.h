#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ui/widget.h"

namespace ly::ui {

class Button : public Widget {
public:
    enum Kind { Primary, Danger, Chip, Ghost, Secondary };
    Button(std::string text, std::function<void()> command, Kind kind = Primary, const char* icon = nullptr,
           float height = 36, float width = -1, std::optional<gfx::Font> font = std::nullopt, float radius = 10);

    void update_look(std::optional<std::string> text = std::nullopt, std::optional<Kind> kind = std::nullopt,
                     std::optional<std::string> icon = std::nullopt, std::optional<bool> enabled = std::nullopt);
    const std::string& text() const { return text_; }
    bool enabled() const { return enabled_; }
    Kind kind() const { return kind_; }

    std::function<void()> command;
    gfx::Font font;
    gfx::Font icon_font;
    float radius;

    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return enabled_ ? Cursor::Hand : Cursor::Arrow; }
    void on_enter() override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;
    void on_up(const MouseEv& e, bool inside) override;

protected:
    struct Cols {
        Color base, hov, fg;
    };
    Cols colors(Kind k) const;
    Color current_bg() const;
    Color current_fg() const;
    std::string text_, icon_;
    Kind kind_, prev_kind_;
    bool enabled_ = true;
    float hp_ = 0, pp_ = 0, kp_ = 1;
    std::string old_icon_;
    float ip_ = 1;
    void fade_hover(int ms);
    void paint_icon(Canvas& c, RectF box, HAlign h, Color fg);
};

class IconButton : public Button {
public:
    IconButton(const char* icon, std::function<void()> command, Kind kind = Ghost, float size = 32,
               std::optional<gfx::Font> font = std::nullopt);
    void paint(Canvas& c) override;
};

class Toggle : public Widget {
public:
    Toggle(BoolVar* var, bool enabled = true);
    BoolVar* var;
    bool enabled;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return enabled ? Cursor::Hand : Cursor::Arrow; }
    void on_down(const MouseEv&) override;

private:
    float p_;
};

struct TextEditor {
    std::wstring buf;
    int caret = 0, anchor = 0;
    float scroll = 0;
    bool secret = false;
    bool multiline = false;
    gfx::Font font;
    HAlign align = HAlign::Left;
    bool dragging = false;

    std::wstring shown() const;
    bool has_sel() const { return caret != anchor; }
    void select_all() {
        anchor = 0;
        caret = static_cast<int>(buf.size());
    }
    void insert(const std::wstring& s);
    void erase_sel();
    int key(unsigned vk, bool ctrl, bool shift);
    bool chr(wchar_t ch);
    void mouse_down(float x, RectF box, int clicks, bool shift);
    void mouse_drag(float x, RectF box);
    void paint(Canvas& c, RectF box, Color text, Color sel_bg, Color sel_fg, bool focused);

private:
    int index_at(float x, RectF box);
    float text_x(RectF box, float tw) const;
    int word_left(int i) const;
    int word_right(int i) const;
};

class Field : public Widget {
public:
    Field(StrVar* var, bool secret = false, float width = 240, HAlign justify = HAlign::Left,
          std::optional<gfx::Font> font = std::nullopt);
    StrVar* var;
    std::function<void()> on_enter_key;
    std::string placeholder;
    const char* icon = nullptr;
    std::string badge;
    float box_h = 38, box_r = 12;
    void set_error(bool on, bool shake = true);
    bool error() const { return error_; }

    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override;
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;
    void on_drag(const MouseEv& e) override;
    void on_up(const MouseEv& e, bool inside) override;
    void on_focus(bool on) override;
    bool on_key(unsigned vk, bool ctrl, bool shift) override;
    void on_char(wchar_t ch) override;

private:
    TextEditor ed_;
    bool secret_;
    bool revealed_ = false;
    bool eye_hover_ = false;
    bool pushing_ = false;
    float focus_p_ = 0;
    bool error_ = false;
    RectF text_box() const;
    RectF eye_box() const;
    void push();
    void pull();
};

class Stepper : public Widget {
public:
    Stepper(StrVar* var, int lo, int hi, int step);
    StrVar* var;
    int lo, hi, step;
    void bump(int d);

    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override { return which_ ? Cursor::Hand : Cursor::IBeam; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;
    void on_drag(const MouseEv& e) override;
    void on_focus(bool on) override;
    bool on_key(unsigned vk, bool ctrl, bool shift) override;
    void on_char(wchar_t ch) override;

private:
    TextEditor ed_;
    int which_ = 0;
    bool pushing_ = false;
    int which(float x) const;
    RectF text_box() const;
    void push();
    void pull();
};

class Segmented : public Widget {
public:
    Segmented(StrVar* var, std::vector<std::pair<std::string, std::string>> options);
    StrVar* var;
    std::vector<std::pair<std::string, std::string>> options;
    SizeF measure_self(float) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_down(const MouseEv& e) override;

private:
    float seg_w() const;
    int index() const;
    float x_ = -1;
};

class Swatches : public Widget {
public:
    Swatches(std::string current, std::function<void(const std::string&)> command);
    std::string current;
    std::function<void(const std::string&)> command;
    std::function<void(RectF)> on_custom;
    SizeF measure_self(float) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;

private:
    int hover_ = -1;
    int at(float x) const;
};

class ColorDots : public Widget {
public:
    ColorDots(StrVar* var, std::vector<std::string> colors);
    StrVar* var;
    std::vector<std::string> colors;
    std::function<void(RectF)> on_custom;
    SizeF measure_self(float) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;

private:
    int hover_ = -1;
    int at(float x) const;
};

class Slider : public Widget {
public:
    Slider(StrVar* var, int lo, int hi, std::string suffix = "", float width = 220);
    StrVar* var;
    int lo, hi;
    std::string suffix;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_down(const MouseEv& e) override;
    void on_drag(const MouseEv& e) override;
    bool on_wheel(float delta, const MouseEv& e) override;

private:
    int value() const;
    void set_from(float x);
    RectF track() const;
};

struct GridItem {
    std::string id;
    std::string name;
    std::string text;
    gfx::Image::Ptr img;
    bool selected = false;
    bool dim = false;
    std::string data;
};

class IconGrid : public Widget {
public:
    IconGrid(float cell, std::function<void(const GridItem&)> on_click,
             std::function<void(const GridItem*)> on_hover = nullptr, bool round = false, float max_h = 0);
    float cell;
    bool round;
    float max_h;
    std::function<void(const GridItem&)> on_click;
    std::function<void(const GridItem*)> on_hover;
    void set_items(std::vector<GridItem> items);
    const std::vector<GridItem>& items() const { return items_; }

    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return hover_ >= 0 ? Cursor::Hand : Cursor::Arrow; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_up(const MouseEv& e, bool inside) override;
    bool on_wheel(float delta, const MouseEv&) override;

private:
    std::vector<GridItem> items_;
    int hover_ = -1;
    float top_ = 0;
    int cols() const;
    float content_h(float w) const;
    int index(float x, float y) const;
    void set_hover(int i);
};

class ServerList : public Widget {
public:
    ServerList(float height, std::function<void(const GridItem&)> on_click);
    std::function<void(const GridItem&)> on_click;
    void set_items(std::vector<GridItem> items, bool keep_scroll = true);
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_up(const MouseEv& e, bool inside) override;
    bool on_wheel(float delta, const MouseEv&) override;

private:
    std::vector<GridItem> items_;
    float row_ = 40, top_ = 0;
    int hover_ = -1;
    int index(float y) const;
};

struct NavItem {
    std::string key;
    const char* glyph = nullptr;
    std::string label;
    std::string badge;
    bool header = false;
    bool active = false;
    gfx::Image::Ptr img;
    std::function<void(Canvas&, RectF, Color)> shape;
};

class Nav : public Widget {
public:
    Nav(std::vector<NavItem> items, std::function<void(const std::string&)> command);
    std::vector<NavItem> items;
    std::function<void(const std::string&)> command;
    void select(const std::string& key, bool animate = true);
    std::string selected() const { return sel_ >= 0 && sel_ < static_cast<int>(items.size()) ? items[sel_].key : ""; }

    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_move(const MouseEv& e) override;
    void on_leave() override;
    void on_down(const MouseEv& e) override;

private:
    float ih_ = 32, hh_ = 28, gap_ = 2;
    std::vector<float> hp_;
    std::vector<float> ys_;
    float total_ = 0;
    void place();
    void fade_hover();
    int sel_ = -1, hover_ = -1;
    float sel_y_ = 0, snap_ = 1;
    int index_at(float y) const;
};

class ScrollView : public Widget {
public:
    ScrollView();
    Box* body;
    float right_gap = 14;
    void scroll(float delta);
    void scroll_to(float off, bool animate = true);
    float offset() const { return off_; }
    float max_offset() const { return max_off(); }

    void layout(RectF r) override;
    void paint(Canvas& c) override;
    Widget* hit(float x, float y) override;
    Widget* frame_at(float x, float y) override;
    bool on_wheel(float delta, const MouseEv&) override;
    float scroll_dy() const override { return off_; }

private:
    float off_ = 0, target_ = 0, content_h_ = 0;
    float max_off() const { return std::max(0.0f, content_h_ - rect.h); }
};

class Skeleton : public Widget {
public:
    explicit Skeleton(int rows = 3, float row_h = 64, bool thumb = true) : rows(rows), row_h(row_h), thumb(thumb) {}
    int rows;
    float row_h;
    bool thumb;
    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;

private:
    bool looping_ = false;
};

class TextArea : public Widget {
public:
    TextArea(StrVar* var, float height = 140, size_t max_chars = 2000);
    StrVar* var;
    std::string placeholder;
    size_t max_chars;
    void set_error(bool on, bool shake = true);
    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override { return Cursor::IBeam; }
    void on_down(const MouseEv& e) override;
    void on_drag(const MouseEv& e) override;
    void on_up(const MouseEv&, bool) override { dragging_ = false; }
    void on_focus(bool on) override;
    bool on_key(unsigned vk, bool ctrl, bool shift) override;
    void on_char(wchar_t ch) override;
    bool on_wheel(float delta, const MouseEv& e) override;

private:
    TextEditor ed_;
    gfx::TextLayout tl_;
    float h_, scroll_ = 0, focus_p_ = 0;
    bool error_ = false, dragging_ = false, follow_ = false;
    RectF inner() const { return rect.inset(14, 12, 14, 12); }
    int index_at(float x, float y);
    void push();
    void caret_into_view();
};

bool has_skeleton(Widget* w);
bool paint_shimmer(Canvas& c, RectF area, const std::function<void(Color)>& shapes);
void reveal_kids(Widget* w);

}
