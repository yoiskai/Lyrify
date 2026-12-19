#include "app/tray.h"

#include <shellapi.h>

#include "core/text.h"

namespace ly::app {

static constexpr UINT WM_TRAY = WM_APP + 41;

Tray::Tray(Hooks hooks) : h_(std::move(hooks)) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = &Tray::proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"YoizentraTray";
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(0, L"YoizentraTray", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, this);
    taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
    icon_ = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                          GetSystemMetrics(SM_CYSMICON), 0));
    tip_ = L"Yoizentra";
    added_ = add();
}

Tray::~Tray() {
    if (added_) {
        NOTIFYICONDATAW n{sizeof n};
        n.hWnd = hwnd_;
        n.uID = 1;
        Shell_NotifyIconW(NIM_DELETE, &n);
    }
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
    if (icon_) DestroyIcon(icon_);
}

bool Tray::add() {
    NOTIFYICONDATAW n{sizeof n};
    n.hWnd = hwnd_;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = icon_;
    wcsncpy_s(n.szTip, tip_.c_str(), _TRUNCATE);
    return Shell_NotifyIconW(NIM_ADD, &n) != FALSE;
}

void Tray::set_tip(const std::string& tip) {
    std::wstring w = widen(tip);
    if (w == tip_) return;
    tip_ = w;
    NOTIFYICONDATAW n{sizeof n};
    n.hWnd = hwnd_;
    n.uID = 1;
    n.uFlags = NIF_TIP;
    wcsncpy_s(n.szTip, tip_.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

void Tray::notify(const std::string& text, const std::string& title) {
    NOTIFYICONDATAW n{sizeof n};
    n.hWnd = hwnd_;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    wcsncpy_s(n.szInfo, widen(text).c_str(), _TRUNCATE);
    wcsncpy_s(n.szInfoTitle, widen(title).c_str(), _TRUNCATE);
    n.dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON;
    n.hBalloonIcon = icon_;
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

void Tray::menu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"Open Yoizentra");
    SetMenuDefaultItem(m, 1, FALSE);
    AppendMenuW(m, MF_STRING, 2, (h_.running && h_.running()) ? L"Stop sharing" : L"Start sharing");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"Play / Pause");
    AppendMenuW(m, MF_STRING, 4, L"Next track");
    AppendMenuW(m, MF_STRING, 5, L"Previous track");
    AppendMenuW(m, MF_STRING | ((h_.overlay_on && h_.overlay_on()) ? MF_CHECKED : 0), 6, L"Desktop lyrics");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 7, L"Quit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, p.x, p.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(m);
    auto call = [](const std::function<void()>& f) {
        if (f) f();
    };
    switch (cmd) {
    case 1: call(h_.open); break;
    case 2: call(h_.toggle); break;
    case 3: call(h_.play_pause); break;
    case 4: call(h_.next); break;
    case 5: call(h_.prev); break;
    case 6: call(h_.overlay); break;
    case 7: call(h_.quit); break;
    }
}

LRESULT CALLBACK Tray::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* self = reinterpret_cast<Tray*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (self) {
        if (msg == WM_TRAY) {
            switch (LOWORD(lp)) {
            case WM_LBUTTONUP:
            case WM_LBUTTONDBLCLK:
                if (self->h_.open) self->h_.open();
                return 0;
            case WM_RBUTTONUP:
            case WM_CONTEXTMENU:
                self->menu();
                return 0;
            }
            return 0;
        }
        if (msg == self->taskbar_created_ && msg != 0) {
            self->added_ = self->add();
            return 0;
        }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}
