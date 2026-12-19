#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace ly::app {

class Tray {
public:
    struct Hooks {
        std::function<void()> open, toggle, play_pause, next, prev, overlay, quit;
        std::function<bool()> running, overlay_on;
    };
    explicit Tray(Hooks hooks);
    ~Tray();
    bool ok() const { return added_; }
    void set_tip(const std::string& tip);
    void notify(const std::string& text, const std::string& title);

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    void menu();
    bool add();
    Hooks h_;
    HWND hwnd_ = nullptr;
    HICON icon_ = nullptr;
    bool added_ = false;
    std::wstring tip_;
    UINT taskbar_created_ = 0;
};

}
