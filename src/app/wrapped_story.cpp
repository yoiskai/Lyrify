#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

#include "app/wrapped_parts.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "wrapped/textscan.h"

#pragma comment(lib, "comdlg32.lib")

namespace ly::app {

using namespace wrapped;

namespace {

const Color WHITE = Color::hex("#ffffff");
constexpr int SLIDE_MS = 6500;

double ease_out(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return 1 - std::pow(1 - t, 3);
}

std::string n(int64_t v) { return fmt_num(v); }
int64_t I(const Json& j) { return j.as_int(); }
double D(const Json& j) { return j.as_num(); }

int argmax(const Json& a, int count) {
    int best = 0;
    for (int i = 1; i < count; ++i)
        if (a[size_t(i)].as_num() > a[size_t(best)].as_num()) best = i;
    return best;
}

std::string two(int v) {
    char b[8];
    std::snprintf(b, sizeof b, "%02d", v);
    return b;
}

}

class Story : public Widget {
public:
    Story(WrappedUi& wr, std::shared_ptr<const Json> data, std::function<void()> on_close)
        : wr_(wr), d_(std::move(data)), on_close_(std::move(on_close)) {
        make_slides();
    }

    ~Story() override { wr_.app.cancel(timer_); }

    void start() {
        if (const char* e = std::getenv("YOIZENTRA_STORY")) {
            hold_ = true;
            go(std::max(0, std::min(std::atoi(e), static_cast<int>(slides_.size()) - 1)));
        } else {
            go(0);
        }
        frame();
    }

    void close() {
        if (closing_) return;
        closing_ = true;
        wr_.app.cancel(timer_);
        auto fn = on_close_;
        App* a = &wr_.app;
        a->after(1, [a, fn] {
            a->remove_cover();
            if (fn) fn();
        });
    }

    void layout(RectF r) override {
        bool resized = r.w != rect.w || r.h != rect.h;
        rect = r;
        if (resized && i_ >= 0) go(i_, false);
    }
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override { return hot_ >= 0 ? Cursor::Hand : Cursor::Arrow; }
    void on_move(const MouseEv& e) override {
        int h = button_at(e.x - rect.x, e.y - rect.y);
        if (h != hot_) {
            hot_ = h;
            invalidate();
        }
    }
    void on_leave() override { hot_ = -1; }
    void on_up(const MouseEv& e, bool inside) override {
        if (!inside || closing_) return;
        float x = e.x - rect.x, y = e.y - rect.y;
        int b = button_at(x, y);
        if (b >= 0) {
            auto fn = buttons_[b].fn;
            fn();
            return;
        }
        go(x > W_ * 0.3f ? i_ + 1 : i_ - 1);
    }
    bool on_key(unsigned vk, bool ctrl, bool) override {
        if (ctrl) return false;
        switch (vk) {
        case VK_RIGHT:
        case VK_SPACE:
        case VK_RETURN: go(i_ + 1); return true;
        case VK_LEFT: go(i_ - 1); return true;
        case VK_ESCAPE: close(); return true;
        }
        return false;
    }
    void on_focus(bool) override {}

    void paint(Canvas& c) override {
        if (i_ < 0) return;
        c.push_clip(rect);
        const StoryTheme& th = STORY_THEMES[i_ % 8];
        paint_story_bg(c, rect, th, 0, static_cast<unsigned>(i_ * 7 + 3));
        double el = (mono() - t0_) * 1000.0;
        float dist = 28;
        for (auto& it : items_) {
            double t = el - it.delay;
            if (t < 0) continue;
            float dy = it.rise ? dist * static_cast<float>(1 - ease_out(t / 560.0)) : 0;
            it.draw(c, rect.x, rect.y + dy, t);
        }
        chrome(c, el);
        c.pop_clip();
    }

private:
    struct Item {
        int delay;
        bool rise;
        std::function<void(Canvas&, float, float, double)> draw;
    };
    struct Btn {
        RectF r;
        std::function<void()> fn;
    };
    WrappedUi& wr_;
    std::shared_ptr<const Json> d_;
    std::function<void()> on_close_;
    std::vector<std::function<void()>> slides_;
    std::vector<Item> items_;
    std::vector<Btn> buttons_;
    int i_ = -1, hot_ = -1;
    double t0_ = 0;
    float W_ = 1000, H_ = 700, k_ = 1;
    UINT_PTR timer_ = 0;
    bool closing_ = false;
    bool hold_ = false;
    std::vector<const Json*> people_, servers_;
    RectF card_box_;

    const Json& d() const { return *d_; }
    const Json& fun() const { return d()["fun"]; }
    const Json& voice() const { return d()["voice"]; }
    StoryTheme th() const { return STORY_THEMES[(i_ < 0 ? 0 : i_) % 8]; }
    Color main_mix(float t) const { return mix(Color::hex(th().main), WHITE, t); }
    Color glow() const { return Color::hex(th().glow); }

    void frame(int ms = 15) {
        double asked = mono();
        timer_ = wr_.app.after(ms, [this, asked] {
            timer_ = 0;
            if (closing_) return;
            bool shown = IsWindowVisible(wr_.app.hwnd()) && !IsIconic(wr_.app.hwnd());
            if (!shown) {
                t0_ += mono() - asked;
                frame(250);
                return;
            }
            if (!hold_ && i_ >= 0 && i_ < static_cast<int>(slides_.size()) - 1 && (mono() - t0_) * 1000 >= SLIDE_MS)
                go(i_ + 1);
            invalidate();
            frame();
        });
    }

    int button_at(float x, float y) const {
        for (size_t b = 0; b < buttons_.size(); ++b)
            if (buttons_[b].r.contains(x, y)) return static_cast<int>(b);
        return -1;
    }

    void go(int i, bool restart = true) {
        if (i >= static_cast<int>(slides_.size())) {
            close();
            return;
        }
        i_ = std::max(0, i);
        if (restart) t0_ = mono();
        items_.clear();
        buttons_.clear();
        hot_ = -1;
        W_ = std::max(300.0f, rect.w);
        H_ = std::max(300.0f, rect.h);
        k_ = std::max(0.75f, std::min(1.6f, std::min(W_ / 1000.0f, H_ / 700.0f)));
        try {
            slides_[i_]();
        } catch (...) {
            items_.clear();
            text(W_ / 2, H_ / 2, "\xE2\x80\xA6", 40);
        }
        buttons_.push_back({{W_ - 46, 22, 40, 40}, [this] { close(); }});
        invalidate();
    }

    void chrome(Canvas& c, double el) {
        int n = static_cast<int>(slides_.size());
        float pad = 18, gap = 5, y = rect.y + 14;
        float seg = (rect.w - 2 * pad - gap * (n - 1)) / n;
        for (int j = 0; j < n; ++j) {
            float x0 = rect.x + pad + j * (seg + gap);
            c.fill_rrect({x0, y - 1.5f, seg, 3}, 1.5f, j < i_ ? WHITE : main_mix(0.35f));
        }
        bool last = i_ >= n - 1;
        float kk = last ? 1.0f : static_cast<float>(std::min(1.0, el / SLIDE_MS));
        float x0 = rect.x + pad + i_ * (seg + gap);
        c.fill_rrect({x0, y - 1.5f, std::max(3.0f, seg * kk), 3}, 1.5f, WHITE);
        bool hot_close = hot_ == static_cast<int>(buttons_.size()) - 1;
        c.text(glyph::CLOSE, F().icon, {rect.r() - 46, rect.y + 22, 40, 40}, hot_close ? glow() : WHITE, HAlign::Center,
               VAlign::Middle);
        c.text("click or \xE2\x86\x92  next   \xC2\xB7   \xE2\x86\x90  back   \xC2\xB7   Esc  close", font('r', 9),
               {rect.x, rect.b() - 30, rect.w, 24}, main_mix(0.6f), HAlign::Center, VAlign::Middle);
    }

    gfx::Font font(char weight, float pt) const {
        gfx::Font f;
        f.family = L"Segoe UI";
        f.size = std::max(8.0f, pt * k_) * 4.0f / 3.0f;
        f.weight = weight == 'b' ? 900 : weight == 's' ? 600 : 400;
        return f;
    }

    SizeF text(float x, float y, const std::string& txt, float pt, char weight = 'b', Color fill = WHITE,
               char anchor = 'c', float width = 0, int delay = 0, bool rise = true) {
        auto tl = std::make_shared<gfx::TextLayout>();
        gfx::Font f = font(weight, pt);
        bool wrap = width > 0;
        HAlign al = anchor == 'c' ? HAlign::Center : anchor == 'e' ? HAlign::Right : HAlign::Left;
        tl->set(txt, f, wrap ? width : gfx::kInf, wrap, al);
        SizeF s = tl->size();
        float bw = wrap ? width : s.w;
        float bx = anchor == 'c' ? x - bw / 2 : anchor == 'e' ? x - bw : x;
        float by = anchor == 'n' ? y : y - s.h / 2;
        items_.push_back({delay, rise, [tl, bx, by, fill](Canvas& c, float ox, float oy, double) {
                              c.layout(*tl, ox + bx, oy + by, fill);
                          }});
        return s;
    }

    void count(float x, float y, int64_t value, float pt, int delay = 0, Color fill = WHITE,
               const std::string& suffix = "") {
        gfx::Font f = font('b', pt);
        items_.push_back({delay, true, [=](Canvas& c, float ox, float oy, double t) {
                              double kk = ease_out(t / 1600.0);
                              std::string s = n(std::llround(value * kk)) + suffix;
                              c.text(s, f, {ox + x - 2000, oy + y - f.size, 4000, f.size * 2}, fill, HAlign::Center,
                                     VAlign::Middle);
                          }});
    }

    void pic(float x, float y, float size, std::function<void(Canvas&, RectF)> fn, int delay = 0, char anchor = 'c') {
        float bx = anchor == 'c' ? x - size / 2 : x;
        float by = y - size / 2;
        items_.push_back({delay, true, [=](Canvas& c, float ox, float oy, double) {
                              fn(c, {ox + bx, oy + by, size, size});
                          }});
    }

    void user_pic(float x, float y, float size, const std::string& uid, const std::string& name, const Json& entry,
                  int delay, char anchor = 'c') {
        auto img = wr_.user_img(uid, entry);
        pic(x, y, size, [img, name, uid](Canvas& c, RectF r) { paint_avatar(c, r, img, name, uid, 0.5f); }, delay,
            anchor);
    }

    void guild_pic(float x, float y, float size, const Json& g, int delay, char anchor = 'c') {
        auto img = wr_.guild_img(g["id"].str(), g);
        std::string name = g["name"].str(), id = g["id"].str();
        pic(x, y, size, [img, name, id](Canvas& c, RectF r) { paint_avatar(c, r, img, name, id, 0.28f); }, delay,
            anchor);
    }

    void emoji(float x, float y, float size, const std::string& e, int delay) {
        auto img = wr_.emoji_img(e);
        pic(x, y, size, [img, e](Canvas& c, RectF r) { paint_emoji(c, r, e, img, WHITE); }, delay);
    }

    void hbar(float x, float y, float w, float h, float frac, Color color, int delay) {
        Color track = mix(Color::hex(th().dark), WHITE, 0.14f);
        items_.push_back({0, false, [=](Canvas& c, float ox, float oy, double) {
                              c.fill_rrect({ox + x, oy + y - h / 2, w, h}, h / 2, track);
                          }});
        items_.push_back({delay, false, [=](Canvas& c, float ox, float oy, double t) {
                              float kk = static_cast<float>(ease_out(t / 1200.0));
                              float bw = std::max(h, h + (w - h) * frac * kk);
                              c.fill_rrect({ox + x, oy + y - h / 2, bw, h}, h / 2, color);
                          }});
    }

    std::string period() const {
        int64_t days = d()["days"].as_int(365);
        return days >= 365 ? "This past year" : "In the last " + std::to_string(days) + " days";
    }

    void make_slides() {
        for (auto& p : d()["people"].arr())
            if (I(p["mine"]) + I(p["theirs"])) people_.push_back(&p);
        for (auto& s : d()["servers"].arr())
            if (I(s["count"])) servers_.push_back(&s);
        slides_ = {[this] { s_intro(); }, [this] { s_total(); }, [this] { s_split(); }};
        if (!people_.empty()) {
            slides_.push_back([this] { s_person(); });
            if (duo_rows().size() >= 2) slides_.push_back([this] { s_duo(); });
            if (people_.size() > 1) slides_.push_back([this] { s_people(); });
        }
        if (D(voice()["total"]) >= 600 && !voice()["with"].empty()) slides_.push_back([this] { s_voice(); });
        if (!servers_.empty()) {
            slides_.push_back([this] { s_server(); });
            if (servers_.size() > 1) slides_.push_back([this] { s_servers(); });
        }
        double hs = 0;
        for (auto& h : fun()["hours"].arr()) hs += h.as_num();
        if (hs > 0) slides_.push_back([this] { s_clock(); });
        if (fun()["busiest"].is_array()) slides_.push_back([this] { s_busiest(); });
        if (!fun()["emoji"].empty()) slides_.push_back([this] { s_emoji(); });
        if (I(fun()["counts"]["laughs"])) slides_.push_back([this] { s_laughs(); });
        if (!fun()["words"].empty()) slides_.push_back([this] { s_words(); });
        slides_.push_back([this] { s_summary(); });
    }

    std::vector<std::pair<std::string, std::string>> duo_rows() const {
        const Json& p = *people_[0];
        std::vector<std::pair<std::string, std::string>> rows;
        if (I(p["streak"]) > 1) rows.emplace_back(std::to_string(I(p["streak"])), "days in a row, your longest streak");
        int64_t st = I(p["starts_me"]) + I(p["starts_them"]);
        if (st >= 3) {
            int64_t pc = I(p["starts_me"]) * 100 / st;
            rows.emplace_back(std::to_string(pc >= 50 ? pc : 100 - pc) + "%",
                              pc >= 50 ? "of your conversations were started by you"
                                       : "of your conversations were started by " + p["name"].str());
        }
        if (I(p["call_secs"])) rows.emplace_back(fmt_hm(D(p["call_secs"])), "on " + n(I(p["calls"])) + " calls together");
        if (p["reply_me"].is_number() && p["reply_them"].is_number())
            rows.emplace_back(fmt_gap(D(p["reply_me"])),
                              "your typical reply  \xC2\xB7  " + p["name"].str() + ": " + fmt_gap(D(p["reply_them"])));
        if (I(p["active_days"]))
            rows.emplace_back(std::to_string(I(p["active_days"])),
                              "days you talked, out of " + std::to_string(d()["days"].as_int(365)));
        if (rows.size() > 4) rows.resize(4);
        return rows;
    }

    void s_intro() {
        const Json& u = d()["user"];
        float sz = 150 * k_;
        user_pic(W_ / 2, H_ * 0.29f, sz, u["id"].str(), u["name"].str("?"), u, 100);
        std::string nm = u["name"].str();
        text(W_ / 2, H_ * 0.47f, "Hey, " + (nm.empty() ? std::string("you") : nm), 20, 's', WHITE, 'c', 0, 350);
        text(W_ / 2, H_ * 0.61f, "Your Discord year\nis wrapped.", 46, 'b', WHITE, 'c', 0, 600);
        auto f = [](double ts) { return local_time_str("%d %b %Y", ts); };
        text(W_ / 2, H_ * 0.77f, f(D(d()["since"])) + "  to  " + f(D(d()["when"])), 13, 'r', main_mix(0.75f), 'c',
             0, 900);
    }

    void s_total() {
        text(W_ / 2, H_ * 0.27f, period() + " you sent", 22, 's', WHITE, 'c', 0, 100);
        count(W_ / 2, H_ * 0.44f, I(d()["total"]), 92, 400);
        text(W_ / 2, H_ * 0.58f, "messages", 30, 'b', WHITE, 'c', 0, 700);
        double per_day = D(d()["total"]) / std::max<int64_t>(1, d()["days"].as_int(365));
        int64_t avg = I(fun()["avg_len"]);
        int64_t pages = I(d()["total"]) * std::max<int64_t>(10, avg ? avg : 25) / 1800;
        text(W_ / 2, H_ * 0.70f,
             "That's about " + fmt_f(per_day, 0) + " a day, roughly " + n(pages) + " pages of text.", 15, 'r',
             WHITE, 'c', W_ * 0.8f, 1200);
    }

    void s_split() {
        text(W_ / 2, H_ * 0.19f, "Where did they go?", 40, 'b', WHITE, 'c', 0, 100);
        struct R {
            const char* label;
            int64_t n;
            const char* col;
        };
        R rows[] = {{"Servers", I(d()["server_total"]), "#a3e635"},
                    {"DMs", I(d()["dm_total"]), "#22d3ee"},
                    {"Group chats", I(d()["group_total"]), "#facc15"}};
        int64_t top = 1;
        for (auto& r : rows) top = std::max(top, r.n);
        int64_t tot = std::max<int64_t>(1, I(d()["total"]));
        float x0 = W_ * 0.18f, x1 = W_ * 0.82f;
        for (int j = 0; j < 3; ++j) {
            float y = H_ * (0.36f + j * 0.17f);
            text(x0, y, rows[j].label, 22, 's', WHITE, 'w', 0, 400 + j * 200);
            text(x1, y, n(rows[j].n) + "  \xC2\xB7  " + std::to_string(rows[j].n * 100 / tot) + "%", 18, 's', WHITE, 'e', 0,
                 400 + j * 200);
            hbar(x0, y + 34 * k_, x1 - x0, 14 * k_, static_cast<float>(rows[j].n) / top, Color::hex(rows[j].col),
                 600 + j * 200);
        }
    }

    void s_person() {
        const Json& p = *people_[0];
        int64_t both = I(p["mine"]) + I(p["theirs"]);
        text(W_ / 2, H_ * 0.17f, "Your #1 person", 22, 's', WHITE, 'c', 0, 100);
        user_pic(W_ / 2, H_ * 0.39f, 170 * k_, p["id"].str(), p["name"].str(), p, 300);
        text(W_ / 2, H_ * 0.61f, p["name"].str(), 50, 'b', WHITE, 'c', W_ * 0.9f, 650);
        text(W_ / 2, H_ * 0.72f, n(both) + " messages between you", 20, 's', WHITE, 'c', 0, 950);
        std::string extra = I(p["call_secs"]) ? "   \xC2\xB7   " + fmt_hm(D(p["call_secs"])) + " on calls" : "";
        text(W_ / 2, H_ * 0.79f,
             "you sent " + n(I(p["mine"])) + "   \xC2\xB7   they sent " + n(I(p["theirs"])) + extra, 14, 'r',
             main_mix(0.75f), 'c', W_ * 0.9f, 1150);
    }

    void s_duo() {
        const Json& p = *people_[0];
        text(W_ / 2, H_ * 0.14f, "You & " + p["name"].str(), 36, 'b', WHITE, 'c', W_ * 0.9f, 100);
        auto rows = duo_rows();
        std::vector<std::pair<float, float>> spots =
            rows.size() > 2 ? std::vector<std::pair<float, float>>{{0.3f, 0.36f}, {0.7f, 0.36f}, {0.3f, 0.66f}, {0.7f, 0.66f}}
                            : std::vector<std::pair<float, float>>{{0.3f, 0.45f}, {0.7f, 0.45f}};
        for (size_t j = 0; j < rows.size() && j < spots.size(); ++j) {
            auto [fx, fy] = spots[j];
            text(W_ * fx, H_ * fy, rows[j].first, 46, 'b', j == 0 ? glow() : WHITE, 'c', 0, 400 + static_cast<int>(j) * 220);
            text(W_ * fx, H_ * (fy + 0.1f), rows[j].second, 13, 'r', main_mix(0.8f), 'c', W_ * 0.34f,
                 550 + static_cast<int>(j) * 220);
        }
    }

    void list(const std::string& title,
              const std::vector<std::tuple<std::function<void(Canvas&, RectF)>, std::string, std::string>>& rows) {
        text(W_ / 2, H_ * 0.15f, title, 38, 'b', WHITE, 'c', 0, 100);
        float step = H_ * 0.125f;
        for (size_t j = 0; j < rows.size() && j < 5; ++j) {
            float y = H_ * 0.31f + j * step;
            int dl = 350 + static_cast<int>(j) * 170;
            auto& [painter, name, val] = rows[j];
            text(W_ * 0.2f, y, std::to_string(j + 1), 26, 'b', j == 0 ? glow() : WHITE, 'e', 0, dl);
            float ps = 58 * k_;
            pic(W_ * 0.23f, y, ps, painter, dl, 'w');
            text(W_ * 0.23f + 70 * k_, y, name, 20, 's', WHITE, 'w', W_ * 0.38f, dl);
            text(W_ * 0.8f, y, val, 16, 's', main_mix(0.8f), 'e', 0, dl);
        }
    }

    void s_people() {
        std::vector<std::tuple<std::function<void(Canvas&, RectF)>, std::string, std::string>> rows;
        for (auto* pp : people_) {
            const Json& p = *pp;
            auto img = wr_.user_img(p["id"].str(), p);
            std::string name = p["name"].str(), id = p["id"].str();
            rows.emplace_back([img, name, id](Canvas& c, RectF r) { paint_avatar(c, r, img, name, id, 0.5f); }, name,
                              n(I(p["mine"]) + I(p["theirs"])));
            if (rows.size() >= 5) break;
        }
        list("Your top people", rows);
    }

    void s_voice() {
        const Json& v = voice();
        text(W_ / 2, H_ * 0.13f, period() + " you spent", 22, 's', WHITE, 'c', 0, 100);
        double hrs = D(v["total"]) / 3600;
        if (hrs >= 10) {
            count(W_ / 2, H_ * 0.28f, static_cast<int64_t>(hrs), 80, 350);
            text(W_ / 2, H_ * 0.40f, "hours on voice & calls", 26, 'b', WHITE, 'c', 0, 650);
        } else {
            count(W_ / 2, H_ * 0.28f, static_cast<int64_t>(D(v["total"]) / 60), 80, 350);
            text(W_ / 2, H_ * 0.40f, "minutes on voice & calls", 26, 'b', WHITE, 'c', 0, 650);
        }
        for (size_t j = 0; j < v["with"].size() && j < 3; ++j) {
            const Json& x = v["with"][j];
            float y = H_ * (0.55f + j * 0.115f);
            int dl = 900 + static_cast<int>(j) * 180;
            user_pic(W_ * 0.27f, y, 50 * k_, x["id"].str(), x["name"].str("?"), x, dl, 'w');
            text(W_ * 0.27f + 64 * k_, y, x["name"].str("?"), 19, 's', WHITE, 'w', W_ * 0.33f, dl);
            text(W_ * 0.76f, y, fmt_hm(D(x["total"])), 18, 'b', j == 0 ? glow() : main_mix(0.85f), 'e', 0, dl);
        }
    }

    void s_server() {
        const Json& g = *servers_[0];
        text(W_ / 2, H_ * 0.16f, "Your #1 server", 22, 's', WHITE, 'c', 0, 100);
        guild_pic(W_ / 2, H_ * 0.37f, 160 * k_, g, 300);
        text(W_ / 2, H_ * 0.58f, g["name"].str(), 46, 'b', WHITE, 'c', W_ * 0.9f, 650);
        text(W_ / 2, H_ * 0.69f,
             n(I(g["count"])) + " of your messages  \xC2\xB7  " +
                 std::to_string(I(g["count"]) * 100 / std::max<int64_t>(1, I(d()["total"]))) +
                 "% of everything you sent",
             18, 's', WHITE, 'c', W_ * 0.85f, 950);
        const Json& ch = g["channels"].empty() && !d().contains("v") ? d()["channels"] : g["channels"];
        if (!ch.empty())
            text(W_ / 2, H_ * 0.77f,
                 "Your spot: #" + ch[size_t(0)]["name"].str() + "  (" + n(I(ch[size_t(0)]["count"])) + ")", 15, 'r',
                 main_mix(0.75f), 'c', 0, 1200);
    }

    void s_servers() {
        std::vector<std::tuple<std::function<void(Canvas&, RectF)>, std::string, std::string>> rows;
        for (auto* gp : servers_) {
            const Json& g = *gp;
            auto img = wr_.guild_img(g["id"].str(), g);
            std::string name = g["name"].str(), id = g["id"].str();
            rows.emplace_back([img, name, id](Canvas& c, RectF r) { paint_avatar(c, r, img, name, id, 0.28f); }, name,
                              n(I(g["count"])));
            if (rows.size() >= 5) break;
        }
        list("Where you hung out", rows);
    }

    void s_clock() {
        const Json& hours = fun()["hours"];
        const Json& days = fun()["days"];
        int hr = argmax(hours, 24);
        std::string day = days.size() == 7 ? WEEKDAYS[argmax(days, 7)] : "Monday";
        std::string persona, emo;
        if (hr < 5 || hr >= 23) persona = "Night owl", emo = "\xF0\x9F\xA6\x89";
        else if (hr < 10) persona = "Early bird", emo = "\xF0\x9F\x90\xA6";
        else if (hr < 15) persona = "Lunch-break chatter", emo = "\xF0\x9F\x8D\x94";
        else if (hr < 19) persona = "Afternoon regular", emo = "\xE2\x98\x80\xEF\xB8\x8F";
        else persona = "Evening talker", emo = "\xF0\x9F\x8C\x99";
        text(W_ / 2, H_ * 0.13f, "Your clock says\xE2\x80\xA6", 20, 's', WHITE, 'c', 0, 100);
        emoji(W_ / 2, H_ * 0.28f, 96 * k_, emo, 300);
        text(W_ / 2, H_ * 0.43f, persona, 46, 'b', WHITE, 'c', 0, 550);
        text(W_ / 2, H_ * 0.52f, "Most active around " + two(hr) + ":00  \xC2\xB7  " + day + "s are your day", 16, 'r',
             WHITE, 'c', 0, 850);
        double top = 1;
        for (auto& h : hours.arr()) top = std::max(top, h.as_num());
        float x0 = W_ * 0.14f, x1 = W_ * 0.86f, base = H_ * 0.86f, mh = H_ * 0.24f;
        float bw = (x1 - x0) / 24;
        Color dim = main_mix(0.45f), lab = main_mix(0.7f);
        gfx::Font lf = font('r', 9);
        lf.size = 9 * 4.0f / 3.0f;
        for (int j = 0; j < 24; ++j) {
            float bx = x0 + j * bw + bw * 0.15f;
            Color col = j == hr ? WHITE : dim;
            float h = static_cast<float>(mh * hours[size_t(j)].as_num() / top);
            items_.push_back({1000 + j * 30, false, [=](Canvas& c, float ox, float oy, double t) {
                                  float kk = static_cast<float>(ease_out(t / 900.0));
                                  float hh = std::max(1.0f, h * kk);
                                  c.fill_rect({ox + bx, oy + base - hh, bw * 0.7f, hh}, col);
                              }});
            if (j % 6 == 0) {
                std::string l = two(j);
                items_.push_back({0, false, [=](Canvas& c, float ox, float oy, double) {
                                      c.text(l, lf, {ox + bx + bw * 0.35f - 20, oy + base + 6, 40, 16}, lab,
                                             HAlign::Center, VAlign::Middle);
                                  }});
            }
        }
    }

    void s_busiest() {
        const Json& b = fun()["busiest"];
        std::string day = b[size_t(0)].str();
        text(W_ / 2, H_ * 0.18f, "Your busiest day", 22, 's', WHITE, 'c', 0, 100);
        int y, m, dd;
        std::string label = day;
        if (parse_ymd(day, y, m, dd) && m >= 1 && m <= 12) {
            static const char* mon[] = {"January", "February", "March",     "April",   "May",      "June",
                                        "July",    "August",   "September", "October", "November", "December"};
            label = std::to_string(dd) + " " + mon[m - 1];
        }
        text(W_ / 2, H_ * 0.34f, label, 58, 'b', glow(), 'c', 0, 350);
        count(W_ / 2, H_ * 0.52f, I(b[size_t(1)]), 60, 650);
        text(W_ / 2, H_ * 0.62f, "messages in one day", 20, 's', WHITE, 'c', 0, 850);
        int64_t streak = I(fun()["streak"][size_t(0)]);
        if (streak > 1)
            text(W_ / 2, H_ * 0.75f,
                 "Longest streak: " + std::to_string(streak) + " days in a row  \xC2\xB7  active on " +
                     std::to_string(I(fun()["active_days"])) + " of " + std::to_string(d()["days"].as_int(365)) + " days",
                 14, 'r', main_mix(0.75f), 'c', W_ * 0.85f, 1100);
    }

    void s_emoji() {
        const Json& em = fun()["emoji"];
        text(W_ / 2, H_ * 0.15f, "Your go-to emoji", 22, 's', WHITE, 'c', 0, 100);
        std::string e = em[size_t(0)][size_t(0)].str();
        int64_t cnt = I(em[size_t(0)][size_t(1)]);
        if (wr_.emoji_img(e) || emoji_drawable(e)) emoji(W_ / 2, H_ * 0.38f, 160 * k_, e, 300);
        else text(W_ / 2, H_ * 0.38f, emoji_label(e), 60, 'b', WHITE, 'c', 0, 300);
        text(W_ / 2, H_ * 0.58f, "used " + n(cnt) + " times", 30, 'b', WHITE, 'c', 0, 650);
        std::string sub = fun()["exact"].truthy() ? "counted in every one of your " + n(I(fun()["n"])) + " messages"
                                                  : "in your newest messages";
        text(W_ / 2, H_ * 0.65f, sub, 14, 'r', main_mix(0.75f), 'c', 0, 800);
        size_t rest = std::min<size_t>(em.size(), 6);
        if (rest > 1) {
            float gap = W_ * 0.13f;
            float x = W_ / 2 - gap * (rest - 2) / 2;
            for (size_t j = 1; j < rest; ++j) {
                std::string e2 = em[j][size_t(0)].str();
                int dl = 1000 + static_cast<int>(j - 1) * 120;
                float cx = x + (j - 1) * gap;
                emoji(cx, H_ * 0.79f, 58 * k_, e2, dl);
                text(cx, H_ * 0.79f + 46 * k_, n(I(em[j][size_t(1)])), 13, 's', WHITE, 'c', 0, dl);
            }
        }
    }

    void s_laughs() {
        int64_t cnt = I(fun()["counts"]["laughs"]);
        text(W_ / 2, H_ * 0.13f, "You laughed in", 22, 's', WHITE, 'c', 0, 100);
        emoji(W_ / 2, H_ * 0.3f, 110 * k_, "\xF0\x9F\x98\x82", 300);
        count(W_ / 2, H_ * 0.5f, cnt, 84, 550);
        text(W_ / 2, H_ * 0.62f, "messages", 30, 'b', WHITE, 'c', 0, 850);
        double pc = cnt * 100.0 / std::max<int64_t>(1, I(fun()["n"]));
        text(W_ / 2, H_ * 0.74f,
             "That's " + fmt_pct0(pc) + "% of everything you wrote. xD, haha, lol and crying-laughing emoji all count.",
             14, 'r', main_mix(0.75f), 'c', W_ * 0.8f, 1100);
    }

    void s_words() {
        const Json& words = fun()["words"];
        text(W_ / 2, H_ * 0.15f, "Words you kept saying", 34, 'b', WHITE, 'c', 0, 100);
        static const float sizes[] = {56, 44, 36, 30, 26};
        float y = H_ * 0.3f;
        for (size_t j = 0; j < words.size() && j < 5; ++j) {
            std::string wd = words[j][size_t(0)].str();
            Color col = j == 0 ? WHITE : main_mix(0.85f);
            gfx::Font f = font('b', sizes[j]);
            SizeF s = gfx::measure(wd, f);
            int dl = 350 + static_cast<int>(j) * 180;
            text(W_ / 2, y + s.h / 2, wd, sizes[j], 'b', col, 'c', 0, dl);
            text(W_ / 2 + s.w / 2 + 10, y + s.h / 2, "\xC3\x97" + n(I(words[j][size_t(1)])), 13, 's', main_mix(0.75f), 'w',
                 0, dl);
            y += s.h + 4;
        }
    }

    void s_summary() {
        float cw = std::min(W_ * 0.8f, 760 * k_), ch = H_ * 0.74f;
        float cx0 = (W_ - cw) / 2, cy0 = H_ * 0.08f;
        card_box_ = {cx0, cy0, cw, ch};
        auto paint_card = paint_summary(cw, ch);
        items_.push_back({150, true, [paint_card, cx0, cy0](Canvas& c, float ox, float oy, double) {
                              paint_card(c, ox + cx0, oy + cy0);
                          }});
        float by = cy0 + ch + (H_ - cy0 - ch) / 2 - 8;
        auto save = std::make_shared<Pill>("Save image", [this] { save_image(); }, false);
        auto expl = std::make_shared<Pill>("Explore your stats  \xE2\x86\x92", [this] { close(); }, true);
        SizeF s1 = save->measure(1000), s2 = expl->measure(1000);
        RectF r1{W_ / 2 - 10 - s1.w, by - s1.h / 2, s1.w, s1.h}, r2{W_ / 2 + 10, by - s2.h / 2, s2.w, s2.h};
        buttons_.push_back({r1, [this] { save_image(); }});
        buttons_.push_back({r2, [this] { close(); }});
        items_.push_back({0, false, [this, save, expl, r1, r2](Canvas& c, float ox, float oy, double) {
                              save->rect = r1.moved(ox, oy);
                              expl->rect = r2.moved(ox, oy);
                              auto draw = [&](Pill& p, bool hot) {
                                  Color bg = p.light ? (hot ? Color::hex("#e8e8e8") : WHITE)
                                                     : (hot ? Color::hex("#2a2a2a") : Color::hex("#111111"));
                                  c.fill_rrect(p.rect, p.rect.h / 2, bg);
                                  c.text(p.text, p.font, p.rect, p.light ? Color::hex("#000000") : WHITE, HAlign::Center,
                                         VAlign::Middle);
                              };
                              draw(*save, hot_ == 0);
                              draw(*expl, hot_ == 1);
                          }});
    }

    std::function<void(Canvas&, float, float)> paint_summary(float cw, float ch) {
        const Json& u = d()["user"];
        auto av = wr_.user_img(u["id"].str(), u);
        std::string name = u["name"].str().empty() ? std::string("You") : u["name"].str();
        std::string uid = u["id"].str();
        std::tm wt = local_tm(D(d()["when"]));
        std::string year = "Discord Wrapped " + std::to_string(wt.tm_year + 1900);
        std::vector<std::string> tp, ts;
        for (size_t j = 0; j < people_.size() && j < 5; ++j) tp.push_back((*people_[j])["name"].str());
        for (size_t j = 0; j < servers_.size() && j < 5; ++j) ts.push_back((*servers_[j])["name"].str());
        const Json& hours = fun()["hours"];
        double vt = D(voice()["total"]);
        double hs = 0;
        for (auto& h : hours.arr()) hs += h.as_num();
        std::vector<std::pair<std::string, std::string>> stats = {{"Messages", n(I(d()["total"]))}};
        if (vt >= 600) stats.emplace_back("On voice", fmt_hm(vt));
        else stats.emplace_back("Peak hour", hs > 0 ? two(argmax(hours, 24)) + ":00" : "none");
        stats.emplace_back("Servers", std::to_string(servers_.size()));
        std::vector<std::pair<std::string, gfx::Image::Ptr>> ems;
        for (size_t j = 0; j < fun()["emoji"].size() && j < 3; ++j) {
            std::string e = fun()["emoji"][j][size_t(0)].str();
            ems.emplace_back(e, wr_.emoji_img(e));
        }
        Color bg = mix(Color::hex(th().dark), Color::hex("#000000"), 0.35f).with_alpha(235 / 255.0f);
        Color dim = main_mix(0.6f), gl = glow();
        float k = k_;
        gfx::Font fb22 = font('b', 22), fs12 = font('s', 12), fs10 = font('s', 10), fs14 = font('s', 14),
                  fb24 = font('b', 24);
        return [=](Canvas& c, float x, float y) {
            c.fill_rrect({x, y, cw, ch}, 22, bg);
            float pad = 28 * k;
            paint_avatar(c, {x + pad, y + pad, 64 * k, 64 * k}, av, name, uid, 0.5f);
            float tx = x + pad + 78 * k;
            c.text(name, fb22, {tx, y + pad + 6, cw - (tx - x) - pad, fb22.size * 1.4f}, WHITE, HAlign::Left,
                   VAlign::Top, false, true);
            c.text(year, fs12, {tx, y + pad + 40 * k, cw, fs12.size * 1.4f}, gl);
            float colx[2] = {x + pad, x + cw / 2 + pad / 2};
            float y0 = y + pad + 100 * k;
            for (int col = 0; col < 2; ++col) {
                c.text(col == 0 ? "TOP PEOPLE" : "TOP SERVERS", fs10, {colx[col], y0, cw / 2, fs10.size * 1.4f}, dim);
                auto& rows = col == 0 ? tp : ts;
                std::vector<std::string> list = rows.empty() ? std::vector<std::string>{"none"} : rows;
                for (size_t j = 0; j < list.size(); ++j)
                    c.text(std::to_string(j + 1) + "  " + list[j], fs14,
                           {colx[col], y0 + 26 * k + j * 28 * k, cw / 2 - pad * 1.5f, fs14.size * 1.4f}, WHITE,
                           HAlign::Left, VAlign::Top, false, true);
            }
            float yb = y + ch - pad - 56 * k;
            for (size_t j = 0; j < stats.size(); ++j) {
                float sx = x + pad + j * (cw - 2 * pad) / 3;
                c.text(upper(stats[j].first), fs10, {sx, yb, cw / 3, fs10.size * 1.4f}, dim);
                c.text(stats[j].second, fb24, {sx, yb + 18 * k, cw / 3, fb24.size * 1.4f}, WHITE);
            }
            float ex = x + cw - pad;
            for (auto it = ems.rbegin(); it != ems.rend(); ++it) {
                float s = 40 * k;
                paint_emoji(c, {ex - s, yb + 30 * k - s / 2, s, s}, it->first, it->second, WHITE);
                ex -= 46 * k;
            }
        };
    }

    void save_image() {
        float pad = 20;
        RectF cb = card_box_;
        float sc = wr_.app.scale();
        int w = static_cast<int>((cb.w + 2 * pad) * sc), h = static_cast<int>((cb.h + 2 * pad) * sc);
        auto paint_card = paint_summary(cb.w, cb.h);
        int idx = i_;
        RectF full = rect;
        auto img = gfx::render_offscreen(w, h, sc, [&](Canvas& c) {
            RectF bgr{-(cb.x - pad), -(cb.y - pad), full.w, full.h};
            paint_story_bg(c, bgr, STORY_THEMES[idx % 8], 0, static_cast<unsigned>(idx * 7 + 3));
            paint_card(c, pad, pad);
        });
        if (!img) {
            wr_.app.toast("Couldn't capture the image.", glyph::WARN);
            return;
        }
        wchar_t file[MAX_PATH] = L"Discord Wrapped.png";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof ofn;
        ofn.hwndOwner = wr_.app.hwnd();
        ofn.lpstrFilter = L"PNG image\0*.png\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"png";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        double paused_at = mono();
        if (!GetSaveFileNameW(&ofn)) {
            t0_ += mono() - paused_at;
            return;
        }
        t0_ += mono() - paused_at;
        if (img->save_png(file)) wr_.app.toast("Saved your Wrapped image.", glyph::CHECK);
        else wr_.app.toast("Couldn't save the image.", glyph::WARN);
    }
};

void WrappedUi::story() {
    d->story_pending = false;
    if (!d->wrapped || app.category != "wrapped") return;
    auto v = view();
    if (!v) return;
    auto s = std::make_unique<Story>(*this, v, [this] { story_closed(); });
    Story* raw = s.get();
    d->story = raw;
    app.set_cover(std::move(s));
    raw->start();
    raw->focus();
}

void WrappedUi::story_closed() {
    d->story = nullptr;
    if (app.category == "wrapped" && d->wrapped) app.show_page("wr_overview");
}

}
