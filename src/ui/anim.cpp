#include "ui/anim.h"

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <thread>
#include <vector>

#include "core/timeutil.h"
#include "gfx/color.h"

namespace ly::ui {

Anim& anim() {
    static Anim a;
    return a;
}

std::string akey(const char* kind, const void* who) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s:%p", kind, who);
    return buf;
}

namespace {

constexpr UINT WM_STEP = WM_APP + 1;

struct Pacer {
    HWND hwnd = nullptr;
    HANDLE wake = nullptr;
    std::atomic<bool> waiting{false};

    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    void start();
    void loop();
};

Pacer& pacer() {
    static Pacer* p = new Pacer;
    return *p;
}

LRESULT CALLBACK Pacer::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_STEP) {
        pacer().waiting = false;
        anim().tick();
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void Pacer::start() {
    if (hwnd) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = &Pacer::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"YoizentraAnim";
    RegisterClassW(&wc);
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread([this] { loop(); }).detach();
}

void Pacer::loop() {
    double last = 0;
    for (;;) {
        WaitForSingleObject(wake, INFINITE);
        if (FAILED(DwmFlush()) || mono() - last < 0.002) Sleep(10);
        last = mono();
        if (!waiting.exchange(true) && !PostMessageW(hwnd, WM_STEP, 0, 0)) waiting = false;
    }
}

}

void Anim::ensure_running() {
    if (running_) return;
    running_ = true;
    pacer().start();
    SetEvent(pacer().wake);
}

void Anim::run(const std::string& key, int ms, Fn fn, Done done, Ease ease) {
    cancel(key);
    if (!enabled || ms <= 0) {
        fn(1.0);
        if (done) done();
        return;
    }
    Job j{mono(), ms, std::move(fn), std::move(done), ease ? ease : &ease_out, ++serial_};
    j.fn(j.ease(0.0));
    jobs_[key] = std::move(j);
    ensure_running();
}

void Anim::cancel(const std::string& key) {
    jobs_.erase(key);
    frames_.erase(key);
}

void Anim::every_frame(const std::string& key, std::function<bool()> fn) {
    frames_[key] = std::move(fn);
    ensure_running();
}

void Anim::tick() {
    double now = mono();
    std::vector<std::string> keys;
    keys.reserve(jobs_.size());
    for (auto& [k, _] : jobs_) keys.push_back(k);
    for (auto& k : keys) {
        auto it = jobs_.find(k);
        if (it == jobs_.end()) continue;
        int serial = it->second.serial;
        double t = std::min(1.0, (now - it->second.start) * 1000.0 / it->second.ms);
        Fn fn = it->second.fn;
        Ease ease = it->second.ease;
        fn(ease(t));
        if (t >= 1.0) {
            it = jobs_.find(k);
            if (it != jobs_.end() && it->second.serial == serial) {
                Done d = std::move(it->second.done);
                jobs_.erase(it);
                if (d) d();
            }
        }
    }
    if (!frames_.empty()) {
        std::vector<std::string> fk;
        for (auto& [k, _] : frames_) fk.push_back(k);
        for (auto& k : fk) {
            auto it = frames_.find(k);
            if (it == frames_.end()) continue;
            auto fn = it->second;
            if (!fn()) {
                it = frames_.find(k);
                if (it != frames_.end()) frames_.erase(it);
            }
        }
    }
    if (jobs_.empty() && frames_.empty() && running_) {
        ResetEvent(pacer().wake);
        running_ = false;
    }
}

}
