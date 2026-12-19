#pragma once
#include <windows.h>

#include <memory>
#include <string>

#include "gfx/d2d.h"
#include "ui/widget.h"

namespace ly::ui {

class Window {
public:
    Window();
    virtual ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    bool create(const wchar_t* title, DWORD style, DWORD ex_style, int x, int y, int w, int h,
                HWND owner = nullptr, const wchar_t* class_name = L"YoizentraWindow");
    HWND hwnd() const { return hwnd_; }
    float scale() const { return scale_; }
    int px(float dip) const { return static_cast<int>(dip * scale_ + 0.5f); }
    float dip(int pixels) const { return pixels / scale_; }
    SizeF client() const;

    Widget* root() const { return root_.get(); }
    template <class W, class... A>
    W* set_root(A&&... a) {
        auto p = std::make_unique<W>(std::forward<A>(a)...);
        W* raw = p.get();
        set_root_ptr(std::move(p));
        return raw;
    }
    void set_root_ptr(std::unique_ptr<Widget> w);

    bool dump_frame(const std::wstring& path);

    void invalidate();
    void invalidate_rect(RectF r);
    void relayout();
    void paint_now();

    Widget* hover() const { return hover_; }
    Widget* focus_widget() const { return focus_; }
    void set_focus(Widget* w);
    void refresh_hover();

    static void forget(Widget* w);

    Color clear_color = Color::hex("#000000");
    void set_transparent(bool on);
    void release_target() { rt_.Reset(); }

protected:
    virtual LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    virtual bool on_shortcut(unsigned vk, bool ctrl, bool shift, bool alt) { return false; }
    virtual void on_wheel_unused(float delta) {}
    virtual void before_paint() {}
    virtual void after_paint(Canvas&) {}
    virtual void on_resized() {}
    virtual void on_dpi() {}

    HWND hwnd_ = nullptr;
    float scale_ = 1.0f;

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    void render(const RECT& upd);
    MouseEv make_ev(Widget* w, float x, float y, WPARAM wp) const;
    void set_hover(Widget* w);
    void mouse_move(float x, float y, WPARAM wp);

    std::unique_ptr<Widget> root_;
    gfx::ComPtr<ID2D1HwndRenderTarget> rt_;
    int gen_ = 0;
    bool need_layout_ = true;
    bool full_paint_ = true;
    bool transparent_ = false;
    bool moving_ = false;
    bool dragging_ = false;
    bool tracking_ = false;
    Widget* hover_ = nullptr;
    Widget* lit_ = nullptr;
    void light_under(float x, float y);
    Widget* focus_ = nullptr;
    Widget* capture_ = nullptr;
    float last_x_ = -1, last_y_ = -1;
    UINT_PTR caret_timer_ = 0;
};

std::string clipboard_get();
void clipboard_set(const std::string& text);

}
