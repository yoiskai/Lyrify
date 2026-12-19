#include "platform/win.h"

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <stdexcept>

#include "core/app_info.h"
#include "core/paths.h"
#include "core/text.h"

namespace ly::platform {

static const wchar_t* RUN = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

static bool has_run_value(const wchar_t* name) {
    return RegGetValueW(HKEY_CURRENT_USER, RUN, name, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

bool get_autostart() { return has_run_value(L"Yoizentra"); }

void set_autostart(bool on) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS)
        throw std::runtime_error("can't open the startup list");
    LSTATUS r = ERROR_SUCCESS;
    if (on) {
        std::wstring cmd = L"\"" + exe_path().wstring() + L"\" --tray";
        r = RegSetValueExW(k, L"Yoizentra", 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                           static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"Yoizentra");
    }
    RegCloseKey(k);
    if (r != ERROR_SUCCESS) throw std::runtime_error("Windows refused the change");
}

unsigned show_request_message() {
    static const UINT msg = RegisterWindowMessageW(L"Yoizentra.ShowWindow");
    return msg;
}

bool claim_instance(int wait_ms) {
    static HANDLE mutex = nullptr;
    mutex = CreateMutexW(nullptr, FALSE, L"Local\\Yoizentra.SingleInstance");
    for (int waited = 0; mutex && GetLastError() == ERROR_ALREADY_EXISTS && waited < wait_ms; waited += 200) {
        CloseHandle(mutex);
        Sleep(200);
        mutex = CreateMutexW(nullptr, FALSE, L"Local\\Yoizentra.SingleInstance");
    }
    if (!mutex || GetLastError() != ERROR_ALREADY_EXISTS) return true;
    EnumWindows(
        [](HWND h, LPARAM) -> BOOL {
            wchar_t cls[64] = {};
            if (GetClassNameW(h, cls, 64) && std::wstring(cls) == L"YoizentraWindow") {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (pid != GetCurrentProcessId()) {
                    AllowSetForegroundWindow(pid);
                    PostMessageW(h, show_request_message(), 0, 0);
                }
            }
            return TRUE;
        },
        0);
    return false;
}

void allow_dark_menus(bool dark) {
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    using SetMode = int(WINAPI*)(int);
    using Flush = void(WINAPI*)();
    auto set_mode = reinterpret_cast<SetMode>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    auto flush = reinterpret_cast<Flush>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
    if (set_mode) set_mode(dark ? 2 : 3);
    if (flush) flush();
}

void open_folder(const std::wstring& path) { ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void open_url(const std::wstring& url) { ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

}

namespace ly::platform {

static DWORD windows_build() {
    using Fn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    static DWORD build = [] {
        RTL_OSVERSIONINFOW v{sizeof v};
        if (auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))
            fn(&v);
        return v.dwBuildNumber;
    }();
    return build;
}

void set_window_blur(void* hwnd_ptr, bool on, bool blur) {
    HWND hwnd = static_cast<HWND>(hwnd_ptr);
    if (windows_build() >= 22621 && (blur || !on)) {
        int type = on ? 3 : 1;
        DwmSetWindowAttribute(hwnd, 38  , &type, sizeof type);
        MARGINS m = on ? MARGINS{-1, -1, -1, -1} : MARGINS{0, 0, 1, 0};
        DwmExtendFrameIntoClientArea(hwnd, &m);
        return;
    }
    if (windows_build() >= 22621) {
        int type = 1;
        DwmSetWindowAttribute(hwnd, 38, &type, sizeof type);
        MARGINS m{0, 0, 1, 0};
        DwmExtendFrameIntoClientArea(hwnd, &m);
    }
    struct AccentPolicy {
        int state, flags;
        DWORD color;
        int anim;
    } policy{on ? (blur ? 3 : 2) : 0, on && !blur ? 2 : 0, 0, 0};
    struct CompData {
        int attr;
        void* data;
        SIZE_T size;
    } data{19  , &policy, sizeof policy};
    using Fn = BOOL(WINAPI*)(HWND, CompData*);
    static auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    if (fn) fn(hwnd, &data);
}

}
