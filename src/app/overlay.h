#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace ly::app {

class Overlay {
public:
    struct Hooks {
        std::function<int()> size;
        std::function<bool()> show_next;
        std::function<std::string()> pos;
        std::function<void(const std::string&)> moved;
        std::function<void(int)> set_size;
        std::function<void()> toggle_next;
        std::function<void()> open_app;
        std::function<void()> hide;
    };
    explicit Overlay(Hooks hooks);
    ~Overlay();
    void apply_size();
    void render(const std::string& cur, const std::string& nxt, bool dim);
    void reset_pos();

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT, WPARAM, LPARAM);
    void draw();
    void menu(POINT pt);

    Hooks h_;
    HWND hwnd_ = nullptr;
    int W_ = 0, H_ = 0;
    float scale_ = 1;
    float l1_ = 0, l2_ = 0, pad_ = 14;
    bool show_next_ = true;
    int size_ = 24;
    bool hover_ = false, tracking_ = false;
    bool dragging_ = false;
    POINT drag_off_{};
    std::string cur_, nxt_;
    bool dim_ = false;
    std::string shown_key_;
};

}
