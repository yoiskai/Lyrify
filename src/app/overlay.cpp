#include "app/overlay.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "gfx/image.h"
#include "ui/theme.h"

namespace ly::app {

using namespace gfx;

Overlay::Overlay(Hooks hooks) : h_(std::move(hooks)) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof wc};
    if (!GetClassInfoExW(inst, L"YoizentraOverlay", &wc)) {
        wc = {sizeof wc};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &Overlay::proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
        wc.lpszClassName = L"YoizentraOverlay";
        RegisterClassExW(&wc);
    }
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"YoizentraOverlay",
                            L"Yoizentra desktop lyrics", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, this);
    apply_size();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

Overlay::~Overlay() {
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
}

void Overlay::apply_size() {
    scale_ = GetDpiForSystem() / 96.0f;
    size_ = h_.size ? h_.size() : 24;
    show_next_ = h_.show_next ? h_.show_next() : true;
    Font f1{L"Segoe UI", ui::pt(static_cast<float>(size_)), 600};
    Font f2{L"Segoe UI", ui::pt(static_cast<float>(std::max(9, static_cast<int>(std::lround(size_ * 0.58))))), 400};
    l1_ = measure("Ag", f1).h * scale_;
    l2_ = measure("Ag", f2).h * scale_;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    auto s = [&](float v) { return static_cast<int>(std::lround(v * scale_)); };
    W_ = std::min(static_cast<int>(sw * 0.86), std::max(s(520), static_cast<int>(l1_ * 26)));
    pad_ = 14;
    H_ = s(pad_) * 2 + static_cast<int>(l1_ * 2) + (show_next_ ? static_cast<int>(l2_) + s(6) : 0);
    int cx = sw / 2, by = sh - s(64);
    std::string p = h_.pos ? h_.pos() : "";
    double px, py;
    if (std::sscanf(p.c_str(), "%lf,%lf", &px, &py) == 2) {
        if (px >= 0 && px <= sw && py >= H_ / 2 && py <= sh + H_ / 2) {
            cx = static_cast<int>(px);
            by = static_cast<int>(py);
        }
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, cx - W_ / 2, by - H_, W_, H_, SWP_NOACTIVATE);
    shown_key_.clear();
    draw();
}

void Overlay::reset_pos() {
    if (h_.moved) h_.moved("");
    apply_size();
}

void Overlay::render(const std::string& cur, const std::string& nxt, bool dim) {
    cur_ = cur;
    nxt_ = nxt;
    dim_ = dim;
    draw();
}

void Overlay::draw() {
    char extra[64];
    std::snprintf(extra, sizeof extra, "|%d|%d|%d|%d|%d", dim_, hover_, W_, H_, size_);
    std::string key = cur_ + "\x01" + nxt_ + extra;
    if (key == shown_key_) return;
    shown_key_ = key;
    float sc = scale_;
    float Wd = W_ / sc, Hd = H_ / sc;
    Font f1{L"Segoe UI", ui::pt(static_cast<float>(size_)), 600};
    Font f2{L"Segoe UI", ui::pt(static_cast<float>(std::max(9, static_cast<int>(std::lround(size_ * 0.58))))), 400};
    bool hover = hover_ || dragging_;
    std::string cur = cur_, nxt = nxt_;
    bool dim = dim_, show_next = show_next_;
    float pad = pad_, l2 = l2_ / sc;
    auto img = render_offscreen(W_, H_, sc, [&](Canvas& c) {
        c.clear(Color{0, 0, 0, 0});
        if (hover) {
            c.fill_rrect({0, 0, Wd, Hd}, 16, Color::hex("#111111"));
            c.stroke_rrect({0.5f, 0.5f, Wd - 1, Hd - 1}, 15.5f, Color::hex("#2c2c2c"));
            c.text("drag to move \xC2\xB7 right-click for options", ui::F().small, {0, 8, Wd - 12, 20},
                   Color::hex("#6f6f6f"), HAlign::Right);
        }
        float y = Hd - pad - (show_next ? l2 + 6 : 0);
        float wrap = Wd - 2 * pad;
        auto outlined = [&](const std::string& s, const Font& f, float top, Color fill, float r) {
            TextLayout tl;
            tl.set(s, f, wrap, true, HAlign::Center);
            float ty = top;
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    if (dx || dy) c.layout(tl, pad + dx * r, ty + dy * r, Color::hex("#000000"));
            c.layout(tl, pad, ty, fill);
            return tl.size().h;
        };
        if (!cur.empty()) {
            TextLayout probe;
            probe.set(cur, f1, wrap, true, HAlign::Center);
            outlined(cur, f1, y - probe.size().h, dim ? Color::hex("#9a9a9a") : Color::hex("#ffffff"), 2);
        }
        if (show_next && !nxt.empty()) outlined(nxt, f2, y + 6, Color::hex("#c9c9c9"), 1);
    });
    if (!img) return;
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), img->w(), -img->h(), 1, 32, BI_RGB};
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib && bits) {
        memcpy(bits, img->pixels().data(), img->pixels().size() * 4);
        HGDIOBJ old = SelectObject(mem, dib);
        RECT r;
        GetWindowRect(hwnd_, &r);
        POINT dst{r.left, r.top}, src{0, 0};
        SIZE sz{img->w(), img->h()};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd_, screen, &dst, &sz, mem, &src, 0, &bf, ULW_ALPHA);
        SelectObject(mem, old);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

void Overlay::menu(POINT pt) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Bigger text");
    AppendMenuW(m, MF_STRING, 2, L"Smaller text");
    AppendMenuW(m, MF_STRING | (show_next_ ? MF_CHECKED : 0), 3, L"Show next line");
    AppendMenuW(m, MF_STRING, 4, L"Reset position");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 5, L"Open Yoizentra");
    AppendMenuW(m, MF_STRING, 6, L"Hide desktop lyrics");
    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(m);
    switch (cmd) {
    case 1: if (h_.set_size) h_.set_size(std::min(64, size_ + 2)); break;
    case 2: if (h_.set_size) h_.set_size(std::max(12, size_ - 2)); break;
    case 3: if (h_.toggle_next) h_.toggle_next(); break;
    case 4: reset_pos(); break;
    case 5: if (h_.open_app) h_.open_app(); break;
    case 6: if (h_.hide) h_.hide(); break;
    }
}

LRESULT CALLBACK Overlay::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        reinterpret_cast<Overlay*>(cs->lpCreateParams)->hwnd_ = h;
    }
    auto* self = reinterpret_cast<Overlay*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
}

LRESULT Overlay::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!tracking_) {
            TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&t);
            tracking_ = true;
        }
        if (!hover_) {
            hover_ = true;
            draw();
        }
        if (dragging_) {
            POINT p;
            GetCursorPos(&p);
            SetWindowPos(hwnd_, nullptr, p.x - drag_off_.x, p.y - drag_off_.y, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (!dragging_) {
            hover_ = false;
            draw();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT p;
        GetCursorPos(&p);
        RECT r;
        GetWindowRect(hwnd_, &r);
        drag_off_ = {p.x - r.left, p.y - r.top};
        dragging_ = true;
        SetCapture(hwnd_);
        return 0;
    }
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            RECT r;
            GetWindowRect(hwnd_, &r);
            char buf[48];
            std::snprintf(buf, sizeof buf, "%d,%d", static_cast<int>(r.left + W_ / 2), static_cast<int>(r.top + H_));
            if (h_.moved) h_.moved(buf);
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (h_.open_app) h_.open_app();
        return 0;
    case WM_RBUTTONUP: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd_, &p);
        menu(p);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        apply_size();
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}
