#include <windows.h>

#include <algorithm>
#include <sstream>

#include "app/app.h"
#include "core/app_info.h"
#include "core/paths.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"
#include "platform/win.h"

namespace ly::app {

namespace {

std::vector<int> parts(std::string v) {
    std::vector<int> out;
    size_t i = 0;
    while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;
    while (i < v.size()) {
        int n = 0;
        bool any = false;
        while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) {
            n = n * 10 + (v[i++] - '0');
            any = true;
        }
        if (!any) break;
        out.push_back(n);
        if (i < v.size() && v[i] == '.') ++i;
        else break;
    }
    return out;
}

bool newer(const std::string& a, const std::string& b) {
    auto x = parts(a), y = parts(b);
    size_t n = std::max(x.size(), y.size());
    x.resize(n, 0);
    y.resize(n, 0);
    return x > y;
}

std::string clean_tag(const std::string& t) {
    size_t i = 0;
    while (i < t.size() && !std::isdigit(static_cast<unsigned char>(t[i]))) ++i;
    return t.substr(i);
}

std::string marked_version(const std::string& body) {
    static const std::string mark = "data-version=\"";
    size_t a = body.find(mark);
    if (a == std::string::npos) return {};
    a += mark.size();
    size_t b = body.find('"', a);
    return b == std::string::npos ? std::string() : clean_tag(body.substr(a, b - a));
}

std::vector<std::string> changelog_lines(const std::string& body) {
    std::vector<std::string> out;
    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        line = trim(line);
        if (line.empty()) continue;
        if (line.rfind("![", 0) == 0 || line.rfind("<img", 0) == 0 || line.rfind("<p", 0) == 0 || line.rfind("</p", 0) == 0) continue;
        bool head = false;
        while (!line.empty() && line[0] == '#') {
            line.erase(0, 1);
            head = true;
        }
        line = trim(line);
        if (line.size() > 1 && (line[0] == '-' || line[0] == '*' || line[0] == '+') && line[1] == ' ')
            line = "\xE2\x80\xA2  " + trim(line.substr(2));
        std::string plain;
        for (char ch : line)
            if (ch != '*' && ch != '`') plain += ch;
        if (head) plain = "\x01" + plain;
        out.push_back(plain);
    }
    return out;
}

std::string my_version() {
    const char* v = std::getenv("YOIZENTRA_AS_VERSION");
    return v && *v ? v : APP_VERSION;
}

}

struct UpdateInfo {
    std::string version, title, body, url;
    int64_t size = 0;
};

namespace {
void paint_badge(Canvas& c, RectF r, double t) {
    float pulse = static_cast<float>(0.5 + 0.5 * std::sin(t * 2.4));
    c.fill_ellipse(r.cx(), r.cy(), r.w / 2 + 6 + 5 * pulse, r.h / 2 + 6 + 5 * pulse, T().accent.with_alpha(0.10f + 0.06f * pulse));
    c.fill_ellipse(r.cx(), r.cy(), r.w / 2, r.h / 2, T().accent);
    Color fg = T().on_accent;
    float cx = r.cx(), top = r.y + r.h * 0.26f, bot = r.y + r.h * 0.62f, wing = r.w * 0.17f, st = r.w * 0.075f;
    c.line(cx, top, cx, bot, fg, st);
    c.line(cx - wing, bot - wing, cx, bot, fg, st);
    c.line(cx + wing, bot - wing, cx, bot, fg, st);
    c.line(r.x + r.w * 0.3f, r.y + r.h * 0.74f, r.x + r.w * 0.7f, r.y + r.h * 0.74f, fg, st);
}
}

class UpdateCover : public Widget {
public:
    UpdateCover(App& a, UpdateInfo info) : app_(a), info_(std::move(info)) {
        card_ = add<Card>(28);
        card_->gap = 6;
        double t0 = mono();
        auto* badge = card_->add<Painter>(64, 64, [t0](Canvas& c, RectF r) { paint_badge(c, r, mono() - t0); });
        badge->align = Align::Center;
        badge->margin = Pad(0, 6, 0, 10);
        badge_ = badge;
        auto* h = a.label(card_, "A new version of Yoizentra is out", F().h1);
        h->halign = HAlign::Center;
        auto* sub = a.label(card_, std::string("Yoizentra ") + info_.version + " is required to go on. You have " + my_version() + ".",
                            F().body, Ink(&Theme::muted));
        sub->halign = HAlign::Center;
        a.label(card_, "What's new", F().bodyb)->margin.t = 14;
        Box* log = card_->add<Box>(Box::Col, 5);
        log->margin.t = 4;
        auto lines = changelog_lines(info_.body);
        if (lines.empty()) lines.push_back("Fixes and improvements.");
        size_t shown = 0;
        for (auto& l : lines) {
            if (++shown > 14) {
                a.label(log, "\xE2\x80\xA6" "and more.", F().small, Ink(&Theme::faint));
                break;
            }
            if (l[0] == '\x01') {
                a.label(log, l.substr(1), F().bodyb)->margin.t = shown > 1 ? 6 : 0;
            } else {
                a.label(log, l, F().body, Ink(&Theme::muted), true);
            }
        }
        status_ = a.label(card_, "", F().small, Ink(&Theme::faint), true);
        status_->margin.t = 6;
        update_ = card_->add<Button>("Update now", [this] { app_.post([this] { start(); }); }, Button::Primary,
                                     glyph::SAVE, 44);
        update_->fixed_w = -1;
        update_->margin.t = 16;
        later_ = card_->add<Button>("Not now", [this] { app_.post([this] { close(); }); }, Button::Ghost, nullptr, 34);
        later_->align = Align::Center;
        later_->margin.t = 4;
        later_->visible = false;
        app_.after(33, [this] { tick(); });
        if (info_.url.empty()) {
            update_->update_look(std::string("Open download page"));
        }
    }

    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    bool on_key(unsigned vk, bool, bool) override {
        if (vk == VK_ESCAPE && later_->visible) app_.post([this] { close(); });
        if (vk == VK_RETURN && !busy_) app_.post([this] { start(); });
        return true;
    }

    ~UpdateCover() override { alive_ = false; }

    void layout(RectF r) override {
        rect = r;
        float w = std::min(540.0f, r.w - 40);
        SizeF s = card_->measure(w);
        float h = std::min(s.h, r.h - 40);
        card_->layout({r.cx() - w / 2, r.cy() - h / 2, w, h});
    }

    void paint(Canvas& c) override {
        Color dim = T().bg;
        dim.a = 0.8f;
        c.fill_rect(rect, dim);
        c.blob(card_->rect.cx(), card_->rect.y + 60, 220, T().accent.with_alpha(0.10f));
        paint_kids(c);
    }

private:
    App& app_;
    UpdateInfo info_;
    Card* card_ = nullptr;
    Label* status_ = nullptr;
    Button *update_ = nullptr, *later_ = nullptr;
    Widget* badge_ = nullptr;
    bool busy_ = false;
    std::shared_ptr<bool> alive_flag_ = std::make_shared<bool>(true);
    bool& alive_ = *alive_flag_;

    void tick() {
        auto alive = alive_flag_;
        if (!*alive) return;
        badge_->invalidate();
        app_.after(33, [this, alive] { if (*alive) tick(); });
    }

    void close() {
        App* a = &app_;
        a->upd_later_ = true;
        a->after(1, [a] { a->remove_cover(); });
    }

    void say(const std::string& s) {
        status_->set_text(s);
        app_.relayout();
    }

    void start() {
        if (busy_) return;
        if (info_.url.empty()) {
            platform::open_url(widen("https://github.com/" + std::string(UPDATE_REPO) + "/releases/latest"));
            close();
            return;
        }
        busy_ = app_.upd_loading_ = true;
        update_->update_look(std::string("Downloading\xE2\x80\xA6"), std::nullopt, std::nullopt, false);
        later_->visible = false;
        say("Getting Yoizentra " + info_.version + "\xE2\x80\xA6 The app restarts by itself when it's done.");
        App* a = &app_;
        std::string url = info_.url;
        int64_t size = info_.size;
        auto alive = alive_flag_;
        a->bg([a, url, size, alive, this] {
            std::string err;
            fs::path next = exe_dir() / L"Yoizentra.new.exe";
            try {
                auto r = net::get(url, {{"User-Agent", "Yoizentra-updater"}, {"Accept", "application/octet-stream"}}, 120000);
                if (!r.ok()) throw std::runtime_error("The download failed (" + std::to_string(r.status) + ").");
                if (r.body.size() < 2 || r.body[0] != 'M' || r.body[1] != 'Z' ||
                    (size > 0 && static_cast<int64_t>(r.body.size()) != size))
                    throw std::runtime_error("The download came out broken. Try again.");
                if (!write_file(next, r.body)) throw std::runtime_error("Couldn't save the new version next to Yoizentra.");
            } catch (const std::exception& e) {
                err = e.what();
            }
            a->post([a, err, next, alive, this] {
                a->upd_loading_ = false;
                if (!err.empty()) {
                    if (!*alive) return;
                    busy_ = false;
                    update_->update_look(std::string("Try again"), std::nullopt, std::nullopt, true);
                    later_->visible = true;
                    say(err);
                    return;
                }
                a->install_update(next);
            });
        });
    }
};

void App::check_update(bool manual) {
    if (!*UPDATE_REPO) {
        if (manual) toast("Updates aren't set up in this copy of Yoizentra.");
        return;
    }
    if (update_busy_) return;
    update_busy_ = true;
    if (manual) toast("Looking for updates\xE2\x80\xA6", glyph::INFO, 1500);
    bg([this, manual] {
        UpdateInfo u;
        std::string err;
        try {
            auto r = net::get("https://api.github.com/repos/" + std::string(UPDATE_REPO) + "/releases/latest",
                              {{"User-Agent", "Yoizentra-updater"}, {"Accept", "application/vnd.github+json"}});
            if (r.status == 404) throw std::runtime_error("No releases yet.");
            if (!r.ok()) throw std::runtime_error("GitHub answered " + std::to_string(r.status) + ".");
            Json j = r.json();
            u.title = j["name"].str();
            u.body = j["body"].str();
            u.version = marked_version(u.body);
            if (u.version.empty()) u.version = clean_tag(j["tag_name"].str());
            for (auto& as : j["assets"].arr()) {
                std::string n = lower(as["name"].str());
                if (n.size() > 4 && n.substr(n.size() - 4) == ".exe") {
                    u.url = as["browser_download_url"].str();
                    u.size = as["size"].as_int();
                    break;
                }
            }
        } catch (const std::exception& e) {
            err = e.what();
        }
        log_line("update: latest=" + u.version + (err.empty() ? "" : " error=" + err));
        post([this, manual, u, err] {
            update_busy_ = false;
            if (!err.empty()) {
                if (manual) toast("Couldn't check for updates: " + err, glyph::WARN);
                return;
            }
            if (u.version.empty() || !newer(u.version, my_version())) {
                if (manual) toast(std::string("You're up to date (") + APP_VERSION + ").", glyph::CHECK);
                return;
            }
            if (upd_loading_) return;
            set_pending_update(std::make_shared<UpdateInfo>(u));
            show_update_prompt(!manual);
        });
    });
}

void App::set_pending_update(std::shared_ptr<UpdateInfo> u) {
    pending_upd_ = std::move(u);
    if (upd_btn_) {
        upd_btn_->visible = pending_upd_ != nullptr;
        if (pending_upd_) upd_btn_->update_look("Update to " + pending_upd_->version);
        relayout();
    }
}

void App::show_update_prompt(bool wait_for_cover) {
    if (!pending_upd_ || upd_loading_) return;
    upd_later_ = false;
    if ((!has_cover() || !wait_for_cover) && IsWindowVisible(hwnd_)) set_cover(std::make_unique<UpdateCover>(*this, *pending_upd_));
    watch_update();
}

void App::watch_update() {
    if (upd_watch_) return;
    upd_watch_ = true;
    after(1000, [this] {
        upd_watch_ = false;
        if (!pending_upd_ || upd_later_) return;
        if (!upd_loading_ && !has_cover() && IsWindowVisible(hwnd_)) set_cover(std::make_unique<UpdateCover>(*this, *pending_upd_));
        watch_update();
    });
}

void App::install_update(const std::filesystem::path& next) {
    fs::path me = exe_path();
    fs::path old = exe_dir() / L"Yoizentra.old.exe";
    std::error_code ec;
    fs::remove(old, ec);
    if (!MoveFileExW(me.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        toast("Couldn't replace Yoizentra.exe (is the folder read-only?).", glyph::WARN, 5000);
        upd_later_ = true;
        remove_cover();
        return;
    }
    if (!MoveFileExW(next.c_str(), me.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old.c_str(), me.c_str(), MOVEFILE_REPLACE_EXISTING);
        toast("Couldn't put the new version in place.", glyph::WARN, 5000);
        upd_later_ = true;
        remove_cover();
        return;
    }
    std::wstring cmd = L"\"" + me.wstring() + L"\" --updated";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(me.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir().c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    quit();
}

void App::after_update_start(bool updated) {
    after(4000, [] {
        std::error_code ec;
        fs::remove(exe_dir() / L"Yoizentra.old.exe", ec);
        fs::remove(exe_dir() / L"Yoizentra.new.exe", ec);
    });
    if (updated) after(1500, [this] { toast(std::string("Updated to Yoizentra ") + APP_VERSION + ".", glyph::CHECK, 4500); });
    if (*UPDATE_REPO) after(updated ? 30000 : 2500, [this] { auto_check(); });
}

void App::update_demo() {
    UpdateInfo u;
    u.version = "4.1";
    u.body = "## New\n- A startup intro with music\n- Save profile in Discord\n\n## Fixed\n- TikTok Check no longer hides the window";
    u.url = "https://example.invalid/Yoizentra.exe";
    set_pending_update(std::make_shared<UpdateInfo>(u));
    show_update_prompt(false);
}

void App::auto_check() {
    check_update(false);
    after(6 * 3600 * 1000, [this] { auto_check(); });
}

}
