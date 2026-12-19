#include "ui/window.h"

#include <cstdlib>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include <fstream>
#include <thread>

#include "core/text.h"
#include "gfx/image.h"

namespace ly::ui {

static std::vector<Window*>& all_windows() {
    static std::vector<Window*> v;
    return v;
}

Window::Window() { all_windows().push_back(this); }

Window::~Window() {
    root_.reset();
    auto& v = all_windows();
    v.erase(std::remove(v.begin(), v.end(), this), v.end());
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
}

void Window::forget(Widget* w) {
    for (Window* win : all_windows()) {
        if (win->hover_ == w) win->hover_ = nullptr;
        if (win->lit_ == w) win->lit_ = nullptr;
        if (win->focus_ == w) win->focus_ = nullptr;
        if (win->capture_ == w) {
            win->capture_ = nullptr;
            if (GetCapture() == win->hwnd_) ReleaseCapture();
        }
    }
}

bool Window::create(const wchar_t* title, DWORD style, DWORD ex_style, int x, int y, int w, int h, HWND owner,
                    const wchar_t* class_name) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof wc};
    if (!GetClassInfoExW(inst, class_name, &wc)) {
        wc = {sizeof wc};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &Window::proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
        wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                                   GetSystemMetrics(SM_CYSMICON), 0));
        wc.lpszClassName = class_name;
        RegisterClassExW(&wc);
    }
    hwnd_ = CreateWindowExW(ex_style, class_name, title, style, x, y, w, h, owner, nullptr, inst, this);
    return hwnd_ != nullptr;
}

SizeF Window::client() const {
    RECT r{};
    GetClientRect(hwnd_, &r);
    return {dip(r.right - r.left), dip(r.bottom - r.top)};
}

void Window::set_root_ptr(std::unique_ptr<Widget> w) {
    hover_ = focus_ = capture_ = lit_ = nullptr;
    root_ = std::move(w);
    root_->win_ = this;
    relayout();
}

void Window::invalidate() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Window::set_transparent(bool on) {
    if (on == transparent_) return;
    transparent_ = on;
    rt_.Reset();
    invalidate();
}

void Window::invalidate_rect(RectF r) {
    if (!hwnd_ || r.w <= 0 || r.h <= 0) return;
    const float slack = FRAME_REACH;
    RECT rc{static_cast<LONG>(std::floor((r.x - slack) * scale_)), static_cast<LONG>(std::floor((r.y - slack) * scale_)),
            static_cast<LONG>(std::ceil((r.r() + slack) * scale_)), static_cast<LONG>(std::ceil((r.b() + slack) * scale_))};
    InvalidateRect(hwnd_, &rc, FALSE);
}

void Window::relayout() {
    bump_layout_gen();
    need_layout_ = true;
    invalidate();
}

void Window::paint_now() {
    if (hwnd_) RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

void Window::set_focus(Widget* w) {
    if (w == focus_) return;
    Widget* old = focus_;
    focus_ = w;
    if (old) old->on_focus(false);
    if (w) w->on_focus(true);
    if (w && w->focusable()) {
        if (!caret_timer_) caret_timer_ = SetTimer(hwnd_, 7001, 530, nullptr);
    } else if (caret_timer_) {
        KillTimer(hwnd_, caret_timer_);
        caret_timer_ = 0;
    }
    invalidate();
}

MouseEv Window::make_ev(Widget* w, float x, float y, WPARAM wp) const {
    MouseEv e;
    e.x = x;
    e.y = y + (w ? w->space_dy() : 0);
    e.shift = (wp & MK_SHIFT) != 0;
    e.ctrl = (wp & MK_CONTROL) != 0;
    return e;
}

void Window::set_hover(Widget* w) {
    if (w == hover_) return;
    Widget* old = hover_;
    hover_ = w;
    if (old) old->on_leave();
    if (w) w->on_enter();
    if (old) old->invalidate();
    if (w) w->invalidate();
}

void Window::light_under(float x, float y) {
    Widget* f = root_ && x >= 0 ? root_->frame_at(x, y) : nullptr;
    if (f) f->move_light(x, y + f->space_dy());
    if (f == lit_) return;
    Widget* old = lit_;
    lit_ = f;
    if (old) old->light_frame(false);
    if (f) f->light_frame(true);
}

static bool made_up_pointer() {
    static const bool on = std::getenv("YOIZENTRA_REC") != nullptr;
    return on;
}

void Window::refresh_hover() {
    if (last_x_ < 0 || capture_ || !root_) return;
    POINT p{};
    GetCursorPos(&p);
    if (!made_up_pointer() && WindowFromPoint(p) != hwnd_) {
        set_hover(nullptr);
        light_under(-1, -1);
        return;
    }
    if (need_layout_) {
        SizeF c = client();
        root_->layout({0, 0, c.w, c.h});
        need_layout_ = false;
    }
    set_hover(root_->hit(last_x_, last_y_));
    light_under(last_x_, last_y_);
}

void Window::mouse_move(float x, float y, WPARAM wp) {
    last_x_ = x;
    last_y_ = y;
    if (!tracking_) {
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&t);
        tracking_ = true;
    }
    if (capture_) {
        capture_->on_drag(make_ev(capture_, x, y, wp));
        return;
    }
    if (!root_) return;
    Widget* h = root_->hit(x, y);
    set_hover(h);
    light_under(x, y);
    if (h) h->on_move(make_ev(h, x, y, wp));
}

void Window::render(const RECT& upd) {
    bool fresh = !rt_;
    if (!rt_) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        float dpi = scale_ * 96.0f;
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, transparent_ ? D2D1_ALPHA_MODE_PREMULTIPLIED
                                                                                                      : D2D1_ALPHA_MODE_IGNORE),
                                                  dpi, dpi);
        auto hp = D2D1::HwndRenderTargetProperties(
            hwnd_, D2D1::SizeU(std::max<LONG>(1, rc.right), std::max<LONG>(1, rc.bottom)),
            D2D1_PRESENT_OPTIONS_RETAIN_CONTENTS);
        if (FAILED(gfx::d2d()->CreateHwndRenderTarget(props, hp, &rt_))) return;
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        gen_ = gfx::new_target_gen();
    }
    before_paint();
    if (need_layout_ && root_) {
        SizeF c = client();
        root_->layout({0, 0, c.w, c.h});
        need_layout_ = false;
    }
    rt_->BeginDraw();
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    gfx::Canvas c(rt_.Get(), gen_);
    RECT cl{};
    GetClientRect(hwnd_, &cl);
    bool partial = !fresh && !full_paint_ && !moving_ && (upd.left > 0 || upd.top > 0 || upd.right < cl.right || upd.bottom < cl.bottom);
    full_paint_ = false;
    RectF dirty{dip(upd.left), dip(upd.top), dip(upd.right - upd.left), dip(upd.bottom - upd.top)};
    if (partial) {
        c.set_dirty(dirty);
        c.push_clip(dirty);
    }
    c.clear(clear_color);
    if (root_) root_->paint(c);
    after_paint(c);
    if (partial) c.pop_clip();
    if (rt_->EndDraw() == D2DERR_RECREATE_TARGET) {
        rt_.Reset();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool Window::dump_frame(const std::wstring& path) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0 || !root_) return false;
    auto img = gfx::render_offscreen(rc.right, rc.bottom, scale_, [this](Canvas& c) {
        c.clear(clear_color);
        root_->paint(c);
        after_paint(c);
    });
    if (!img) return false;
    std::thread([img, path] {
        std::ofstream f(path, std::ios::binary);
        int32_t wh[2] = {img->w(), static_cast<int32_t>(img->pixels().size() / img->w())};
        f.write(reinterpret_cast<const char*>(wh), sizeof wh);
        const auto* px = reinterpret_cast<const uint32_t*>(img->pixels().data());
        std::vector<uint32_t> out;
        for (size_t i = 0, n = img->pixels().size(); i < n;) {
            size_t j = i + 1;
            while (j < n && px[j] == px[i]) ++j;
            out.push_back(static_cast<uint32_t>(j - i));
            out.push_back(px[i]);
            i = j;
        }
        f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size() * 4));
    }).detach();
    return true;
}

LRESULT CALLBACK Window::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Window* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Window*>(cs->lpCreateParams);
        self->hwnd_ = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->scale_ = GetDpiForWindow(h) / 96.0f;
    } else {
        self = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    return self->handle(msg, wp, lp);
}

LRESULT Window::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_ENTERSIZEMOVE:
        moving_ = true;
        break;
    case WM_MOVING:
        dragging_ = true;
        break;
    case WM_SIZING:
        dragging_ = false;
        break;
    case WM_EXITSIZEMOVE:
        moving_ = false;
        dragging_ = false;
        full_paint_ = true;
        relayout();
        SetTimer(hwnd_, 7002, 60, nullptr);
        SetTimer(hwnd_, 7003, 300, nullptr);
        break;
    case WM_WINDOWPOSCHANGED: {
        auto* wpos = reinterpret_cast<WINDOWPOS*>(lp);
        if (!(wpos->flags & SWP_NOSIZE)) full_paint_ = true;
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd_, &ps);
        render(ps.rcPaint);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SIZE:
        if (rt_) rt_->Resize(D2D1::SizeU(std::max<UINT>(1, LOWORD(lp)), std::max<UINT>(1, HIWORD(lp))));
        full_paint_ = true;
        relayout();
        on_resized();
        return 0;
    case WM_DPICHANGED: {
        scale_ = HIWORD(wp) / 96.0f;
        auto* r = reinterpret_cast<RECT*>(lp);
        rt_.Reset();
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        on_dpi();
        relayout();
        return 0;
    }
    case WM_MOUSEMOVE:
        mouse_move(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)), wp);
        return 0;
    case WM_MOUSELEAVE:
        if (made_up_pointer()) return 0;
        tracking_ = false;
        if (!capture_) set_hover(nullptr);
        light_under(-1, -1);
        last_x_ = last_y_ = -1;
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        float x = dip(GET_X_LPARAM(lp)), y = dip(GET_Y_LPARAM(lp));
        if (!root_) return 0;
        Widget* w = root_->hit(x, y);
        set_hover(w);
        Widget* f = w;
        while (f && !f->focusable()) f = f->parent();
        set_focus(f);
        if (w) {
            capture_ = w;
            SetCapture(hwnd_);
            MouseEv e = make_ev(w, x, y, wp);
            e.clicks = msg == WM_LBUTTONDBLCLK ? 2 : 1;
            w->on_down(e);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        float x = dip(GET_X_LPARAM(lp)), y = dip(GET_Y_LPARAM(lp));
        Widget* w = capture_;
        capture_ = nullptr;
        if (GetCapture() == hwnd_) ReleaseCapture();
        if (w) {
            MouseEv e = make_ev(w, x, y, wp);
            bool inside = w->visible && w->rect.contains(e.x, e.y) && w->attached();
            w->on_up(e, inside);
        }
        if (root_ && last_x_ >= 0) mouse_move(x, y, wp);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (capture_ && reinterpret_cast<HWND>(lp) != hwnd_) capture_ = nullptr;
        break;
    case WM_RBUTTONUP: {
        float x = dip(GET_X_LPARAM(lp)), y = dip(GET_Y_LPARAM(lp));
        if (!root_) return 0;
        Widget* w = root_->hit(x, y);
        if (w) {
            MouseEv e = make_ev(w, x, y, wp);
            e.button = 1;
            w->on_up(e, true);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd_, &p);
        float x = dip(p.x), y = dip(p.y);
        float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp));
        Widget* w = root_ ? root_->hit(x, y) : nullptr;
        if (!w && root_ && root_->rect.contains(x, y)) {
            Widget* cur = root_.get();
            float yy = y;
            for (;;) {
                Widget* next = nullptr;
                float dy = cur->scroll_dy();
                for (auto it = cur->kids().rbegin(); it != cur->kids().rend(); ++it) {
                    if ((*it)->visible && (*it)->rect.contains(x, yy + dy)) {
                        next = it->get();
                        break;
                    }
                }
                if (!next) break;
                yy += dy;
                cur = next;
            }
            w = cur;
        }
        for (Widget* k = w; k; k = k->parent()) {
            MouseEv e = make_ev(k, x, y, wp);
            if (k->on_wheel(delta, e)) {
                if (last_x_ >= 0) mouse_move(last_x_, last_y_, 0);
                return 0;
            }
        }
        on_wheel_unused(delta);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            Widget* w = capture_ ? capture_ : hover_;
            LPCWSTR id = IDC_ARROW;
            if (w) {
                switch (w->cursor()) {
                case Cursor::Hand: id = IDC_HAND; break;
                case Cursor::IBeam: id = IDC_IBEAM; break;
                case Cursor::Move: id = IDC_SIZEALL; break;
                case Cursor::SizeWE: id = IDC_SIZEWE; break;
                default: break;
                }
            }
            SetCursor(LoadCursorW(nullptr, id));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
        if (focus_ && focus_->on_key(static_cast<unsigned>(wp), ctrl, shift)) return 0;
        if (on_shortcut(static_cast<unsigned>(wp), ctrl, shift, alt)) return 0;
        if (msg == WM_SYSKEYDOWN) break;
        return 0;
    }
    case WM_CHAR:
        if (focus_ && wp >= 32 && wp != 127) focus_->on_char(static_cast<wchar_t>(wp));
        return 0;
    case WM_TIMER:
        if (wp == 7001) {
            invalidate();
            return 0;
        }
        if (wp == 7002 || wp == 7003) {
            KillTimer(hwnd_, wp);
            full_paint_ = true;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_KILLFOCUS:
        if (capture_) {
            capture_ = nullptr;
        }
        invalidate();
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

std::string clipboard_get() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            out = narrow(p);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

void clipboard_set(const std::string& text) {
    std::wstring w = widen(text);
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
    if (g) {
        memcpy(GlobalLock(g), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
}

}
