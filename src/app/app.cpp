#include "app/app.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <semaphore>

#include "app/overlay.h"
#include "app/roblox_ui.h"
#include "app/games_ui.h"
#include "app/tiktok_ui.h"
#include "app/facebook_ui.h"
#include "app/tray.h"
#include "app/wrapped_ui.h"
#include "core/app_info.h"
#include "core/format.h"
#include "core/paths.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "platform/win.h"

namespace ly::app {

static constexpr UINT WM_INBOX = WM_APP + 1;
static constexpr float TITLE_H = 42;
static constexpr float SIDE_W = 252;
static constexpr float TOP_H = 50;

const std::vector<PageDef>& lyrics_pages() {
    static const std::vector<PageDef> p = {
        {"now", glyph::NOW, "Now Playing"}, {"stats", glyph::STATS, "Stats"}, {"status", glyph::STATUS, "Status"},
        {"lyrics", glyph::LYR, "Library"},
    };
    return p;
}

const std::vector<PageDef>& settings_pages() {
    static const std::vector<PageDef> p = {
        {"feedback", "\xEE\xA2\xBD", "Feedback"},
        {"look", glyph::LOOK, "Appearance"},
        {"general", glyph::GEN, "General"},
    };
    return p;
}

class TitleButton : public Widget {
public:
    TitleButton(const char* g, bool close, std::function<void()> cmd) : glyph(g), close(close), cmd(std::move(cmd)) {
        fixed_w = 46;
        fixed_h = TITLE_H;
    }
    const char* glyph;
    bool close;
    std::function<void()> cmd;
    bool wants_mouse() const override { return true; }
    void on_enter() override { invalidate(); }
    void on_leave() override { invalidate(); }
    void on_up(const MouseEv& e, bool inside) override {
        if (inside && !e.button && cmd) cmd();
    }
    void paint(Canvas& c) override {
        bool h = hovered();
        if (h) c.fill_rect(rect, close ? Color::hex("#e81123") : T().card2);
        Color fg = h ? (close ? Color::hex("#ffffff") : T().text) : T().muted;
        c.text(glyph, F().icon_xs, rect, fg, HAlign::Center, VAlign::Middle);
    }
};

class Stage : public Widget {
public:
    float slide = 0;
    void layout(RectF r) override {
        rect = r;
        for (auto& k : kids_)
            if (k->visible) k->layout(r);
    }
    float scroll_dy() const override { return -slide; }
    void paint(Canvas& c) override {
        c.push_clip(rect.inset(-FRAME_REACH, -FRAME_REACH, -FRAME_REACH, 0));
        D2D1_MATRIX_3X2_F m;
        c.rt()->GetTransform(&m);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Translation(0, std::round(slide)) * m);
        paint_kids(c);
        c.rt()->SetTransform(m);
        c.pop_clip();
    }
};

void paint_yoizentra_mark(Canvas& c, RectF r, Color col);
void paint_yoizentra_mark(Canvas& c, RectF r, Color col) {
    c.fill_svg("M700 90 L930 90 L470 934 L240 934 Z M94 90 L324 90 L462 392 L352 592 Z", 1024, 1024, r, col);
}

void paint_discord_mark(Canvas& c, RectF r, Color col);
void paint_discord_mark(Canvas& c, RectF r, Color col) {
    static const char* clyde =
        "M107.7,8.07A105.15,105.15,0,0,0,81.47,0a72.06,72.06,0,0,0-3.36,6.83A97.68,97.68,0,0,0,49,6.83,72.37,72.37,"
        "0,0,0,45.64,0,105.89,105.89,0,0,0,19.39,8.09C2.79,32.65-1.71,56.6.54,80.21h0A105.73,105.73,0,0,0,32.71,"
        "96.36,77.7,77.7,0,0,0,39.6,85.25a68.42,68.42,0,0,1-10.85-5.18c.91-.66,1.8-1.34,2.66-2a75.57,75.57,0,0,0,"
        "64.32,0c.87.71,1.76,1.39,2.66,2a68.68,68.68,0,0,1-10.87,5.19,77,77,0,0,0,6.89,11.1A105.25,105.25,0,0,0,"
        "126.6,80.22h0C129.24,52.84,122.09,29.11,107.7,8.07ZM42.45,65.69C36.18,65.69,31,60,31,53s5-12.74,11.44-"
        "12.74S54,46,53.89,53,48.84,65.69,42.45,65.69Zm42.24,0C78.41,65.69,73.25,60,73.25,53s5-12.74,11.44-12.74"
        "S96.23,46,96.12,53,91.08,65.69,84.69,65.69Z";
    float h = r.w * 96.36f / 127.14f;
    c.fill_svg(clyde, 127.14f, 96.36f, {r.x, r.cy() - h / 2, r.w, h}, col);
}

static void paint_spotify(Canvas& c, RectF r, Color col) {
    static const char* d =
        "M12 0C5.4 0 0 5.4 0 12s5.4 12 12 12 12-5.4 12-12S18.66 0 12 0zm5.521 17.34c-.24.359-.66.48-1.021.24-2.82-1.74"
        "-6.36-2.101-10.561-1.141-.418.122-.779-.179-.899-.539-.12-.421.18-.78.54-.9 4.56-1.021 8.52-.6 11.64 1.32.42.18"
        ".479.659.301 1.02zm1.44-3.3c-.301.42-.841.6-1.262.3-3.239-1.98-8.159-2.58-11.939-1.38-.479.12-1.02-.12-1.14-.6"
        "-.12-.48.12-1.021.6-1.141C9.6 9.9 15 10.561 18.72 12.84c.361.181.54.78.241 1.2zm.12-3.36C15.24 8.4 8.82 8.16 "
        "5.16 9.301c-.6.179-1.2-.181-1.38-.721-.18-.601.18-1.2.72-1.381 4.26-1.26 11.28-1.02 15.721 1.621.539.3.719 1.02"
        ".419 1.56-.299.421-1.02.599-1.559.3z";
    c.fill_svg(d, 24, 24, r, col);
}

static void paint_updown(Canvas& c, float x, float cy, Color col) {
    gfx::Font f = with_size(F().icon_xs, 6.0f);
    c.text("\xEE\x9C\x8E"  , f, {x, cy - 9, 12, 9}, col, HAlign::Center, VAlign::Middle);
    c.text("\xEE\x9C\x8D"  , f, {x, cy, 12, 9}, col, HAlign::Center, VAlign::Middle);
}

class BrandButton : public Widget {
public:
    BrandButton() { fixed_h = 38; }
    gfx::Image::Ptr img;
    std::function<void(RectF)> click;
    float hp = 0;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void fade(float end) {
        float start = hp;
        animate("bb", 140, [this, start, end](double t) {
            hp = start + (end - start) * static_cast<float>(t);
            invalidate();
        });
    }
    void on_enter() override { fade(1); }
    void on_leave() override { fade(0); }
    void on_up(const MouseEv& e, bool inside) override {
        if (inside && !e.button && click) click(rect.moved(0, -space_dy()));
    }
    void paint(Canvas& c) override {
        if (hp > 0.01f) c.fill_rrect(rect, 8, T().hover.with_alpha(hp));
        float x = rect.x + 8;
        if (img) c.image(*img, {x, rect.cy() - 10, 20, 20}, 1.0f, 5);
        x += 30;
        gfx::Font f = with_size(F().brand, 13.5f);
        float w = gfx::measure("Yoizentra", f).w;
        c.text("Yoizentra", f, {x, rect.y, w + 4, rect.h}, T().text, HAlign::Left, VAlign::Middle);
        paint_updown(c, x + w + 6, rect.cy(), mix(T().muted, T().text, hp));
    }
};

class ProfileChip : public Widget {
public:
    ProfileChip() {
        fixed_h = 52;
        align = Align::Fill;
    }
    std::string name = "Yoizentra", sub;
    bool shim_ = false;
    gfx::Image::Ptr img;
    bool logged = false;
    void paint(Canvas& c) override {
        float av = 32;
        RectF a{rect.x + 8, rect.cy() - av / 2, av, av};
        if (sub.rfind("Connecting", 0) == 0) {
            float tx = a.r() + 10;
            bool more = paint_shimmer(c, rect, [&](Color col) {
                c.fill_ellipse(a.cx(), a.cy(), av / 2, av / 2, col);
                c.fill_rrect({tx, rect.cy() - 12, 92, 10}, 3, col);
                c.fill_rrect({tx, rect.cy() + 4, 62, 8}, 3, col);
            });
            if (more && !shim_) {
                shim_ = true;
                loop("pcskel", [this] {
                    if (sub.rfind("Connecting", 0) != 0) {
                        shim_ = false;
                        invalidate();
                        return false;
                    }
                    if (worth_a_frame()) invalidate();
                    return true;
                });
            }
            return;
        }
        if (img) {
            c.image(*img, a, 1.0f, av / 2);
        } else {
            c.fill_ellipse(a.cx(), a.cy(), av / 2, av / 2, T().card2);
            c.stroke_ellipse(a.cx(), a.cy(), av / 2 - 0.5f, av / 2 - 0.5f, T().line);
            std::string ini = logged && !name.empty() ? upper(u8_head(name, 1)) : "";
            if (!ini.empty()) c.text(ini, F().bodyb, a, T().text, HAlign::Center, VAlign::Middle);
            else c.text(glyph::PERSON, F().icon_s, a.moved(0, 1), T().muted, HAlign::Center, VAlign::Middle);
        }
        if (logged) {
            float dx = a.r() - 4, dy = a.b() - 4;
            c.fill_ellipse(dx, dy, 5.5f, 5.5f, T().bg);
            c.fill_ellipse(dx, dy, 3.8f, 3.8f, GREEN);
        }
        float tx = a.r() + 10, tw = rect.r() - tx - 8;
        c.text(name, F().bodyb, {tx, rect.cy() - 17, tw, 18}, T().text, HAlign::Left, VAlign::Middle, false, true);
        c.text(sub, F().small, {tx, rect.cy() + 1, tw, 16}, T().muted, HAlign::Left, VAlign::Middle, false, true);
    }
};

class TopTabs : public Widget {
public:
    TopTabs() { fixed_h = TOP_H; }
    std::string cat, page;
    float ul = 1;
    void set_page(const std::string& p) {
        if (p == page) return;
        page = p;
        ul = 0;
        animate("ul", 320, [this](double t) {
            ul = static_cast<float>(t);
            invalidate();
        });
    }
    const char* cat_glyph = nullptr;
    const char* page_glyph = nullptr;
    gfx::Image::Ptr cat_img;
    std::function<void(Canvas&, RectF, Color)> cat_shape;
    void paint(Canvas& c) override {
        const Theme& t = T();
        float x = rect.x + 4, cy = rect.cy();
        RectF ib{x, cy - 8, 16, 16};
        if (cat_img) c.image(*cat_img, ib, 0.85f, 4);
        else if (cat_shape) cat_shape(c, ib, t.muted);
        else if (cat_glyph) c.text(cat_glyph, F().icon_s, ib.moved(0, 1).inset(-4, -4, -4, -4), t.muted, HAlign::Center, VAlign::Middle);
        x += 24;
        float cw = gfx::measure(cat, F().nav).w;
        c.text(cat, F().nav, {x, rect.y, cw + 2, rect.h}, t.muted, HAlign::Left, VAlign::Middle);
        x += cw + 24;
        if (page.empty()) return;
        float px = x;
        if (page_glyph) {
            c.text(page_glyph, F().icon_s, {x - 4, rect.y + 1, 24, rect.h}, t.text, HAlign::Center, VAlign::Middle);
            x += 24;
        }
        float pw = gfx::measure(page, F().bodyb).w;
        c.text(page, F().bodyb, {x, rect.y, pw + 2, rect.h}, t.text, HAlign::Left, VAlign::Middle);
        float uw = x + pw - px + 8, k = static_cast<float>(ease_out(ul));
        c.fill_rect({px - 4 + uw * (1 - k) / 2, rect.b() - 2, uw * k, 2}, t.text);
    }
};

class AccountsMenu : public Widget {
public:
    AccountsMenu(App& a, RectF anchor, bool up) : app(a), anchor_(anchor), up_(up) {
        panel = add<Card>(16, &Theme::side, 12);
    }
    App& app;
    Card* panel;
    void start() {
        animate("am", 170, [this](double t) {
            t_ = static_cast<float>(t);
            invalidate();
        });
    }
    void close(std::function<void()> then = nullptr) {
        if (closing_) return;
        closing_ = true;
        float from = t_;
        App* a = &app;
        animate("am", 120, [this, from](double t) {
            t_ = from * static_cast<float>(1 - t);
            invalidate();
        }, [a, then] {
            a->after(1, [a, then] {
                a->remove_cover();
                if (then) then();
            });
        });
    }
    void layout(RectF r) override {
        rect = r;
        float w = std::min(390.0f, r.w - 16);
        float h = panel->measure(w).h;
        float x = std::clamp(anchor_.x, r.x + 8, std::max(r.x + 8, r.r() - w - 8));
        float y = up_ ? anchor_.y - h - 6 : anchor_.b() + 6;
        y = std::clamp(y, r.y + 4, std::max(r.y + 4, r.b() - h - 4));
        panel->layout({x, y, w, h});
    }
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    void on_up(const MouseEv& e, bool) override {
        if (!panel->rect.contains(e.x, e.y)) close();
    }
    bool on_key(unsigned vk, bool, bool) override {
        if (vk == VK_ESCAPE) {
            close();
            return true;
        }
        return false;
    }
    void paint(Canvas& c) override {
        float k = static_cast<float>(ease_out(t_));
        if (k <= 0.01f) return;
        RectF p = panel->rect;
        c.push_layer(p.inset(-30), 0, k);
        c.fill_rrect(p.moved(0, 10).inset(-4), 16, Color::hex("#000000").with_alpha(T().dark ? 0.5f : 0.10f));
        paint_kids(c);
        c.pop_layer();
    }

private:
    RectF anchor_;
    bool up_;
    float t_ = 0;
    bool closing_ = false;
};

struct PopItem {
    const char* glyph;
    std::string label;
    std::function<void()> fn;
    bool danger = false;
};

class Popover : public Widget {
public:
    Popover(App& a, RectF anchor, std::vector<PopItem> items) : app(a), anchor_(anchor), items_(std::move(items)) {}
    App& app;
    void start() {
        animate("pop", 200, [this](double t) {
            t_ = static_cast<float>(t);
            invalidate();
        });
    }
    void close(std::function<void()> then = nullptr) {
        if (closing_) return;
        closing_ = true;
        float from = t_;
        App* a = &app;
        animate("pop", 130, [this, from](double t) {
            t_ = from * static_cast<float>(1 - t);
            invalidate();
        }, [a, then] {
            a->after(1, [a, then] {
                a->remove_cover();
                if (then) then();
            });
        });
    }
    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override { return hover_ >= 0 ? Cursor::Hand : Cursor::Arrow; }
    void on_move(const MouseEv& e) override {
        int h = at(e.x, e.y);
        if (h != hover_) {
            hover_ = h;
            invalidate();
        }
    }
    void on_leave() override {
        hover_ = -1;
        invalidate();
    }
    void on_up(const MouseEv& e, bool) override {
        int i = at(e.x, e.y);
        if (i >= 0) close(items_[i].fn);
        else if (!menu().contains(e.x, e.y)) close();
    }
    bool on_key(unsigned vk, bool, bool) override {
        if (vk == VK_ESCAPE) {
            close();
            return true;
        }
        return false;
    }
    void paint(Canvas& c) override {
        float k = static_cast<float>(ease_out(t_));
        if (k <= 0.01f) return;
        RectF m = menu().moved(0, -8 * (1 - k));
        c.push_layer(m.inset(-12), 0, k);
        paint_glass(c, m.moved(0, 4), 16, Glass::Panel);
        paint_glass(c, m, 16, Glass::Panel);
        for (size_t i = 0; i < items_.size(); ++i) {
            RectF r = row(i).moved(0, -8 * (1 - k));
            if (static_cast<int>(i) == hover_) {
                c.fill_rrect(r, 11, T().sel);
                paint_brackets(c, r, bracket_color(), 0, 7, 1.5f);
            }
            Color fg = items_[i].danger ? DANGER_HI : T().text;
            c.text(items_[i].glyph, F().icon_s, {r.x + 8, r.y + 1, 26, r.h}, items_[i].danger ? fg : T().muted,
                   HAlign::Center, VAlign::Middle);
            c.text(items_[i].label, F().body, {r.x + 42, r.y, r.w - 48, r.h}, fg, HAlign::Left, VAlign::Middle, false,
                   true);
        }
        c.pop_layer();
    }

private:
    RectF anchor_;
    std::vector<PopItem> items_;
    float t_ = 0;
    int hover_ = -1;
    bool closing_ = false;
    RectF menu() const {
        float w = std::max(anchor_.w, 230.0f);
        return {anchor_.x, anchor_.b() + 6, w, items_.size() * 38.0f + 12};
    }
    RectF row(size_t i) const {
        RectF m = menu();
        return {m.x + 6, m.y + 6 + i * 38.0f, m.w - 12, 38};
    }
    int at(float x, float y) const {
        for (size_t i = 0; i < items_.size(); ++i)
            if (row(i).contains(x, y)) return static_cast<int>(i);
        return -1;
    }
};

class Shell : public Widget {
public:
    explicit Shell(App& a) : app(a) {}
    App& app;
    Box* titlebar = nullptr;
    Box* side = nullptr;
    Box* topbar = nullptr;
    Stage* stage = nullptr;
    Widget* cover = nullptr;
    RectF main, side_r, panel;
    float side_w = SIDE_W;

    void layout(RectF r) override {
        rect = r;
        titlebar->layout({r.x, r.y, r.w, TITLE_H});
        side_r = {r.x, r.y + TITLE_H, side_w, r.h - TITLE_H};
        side->visible = side_w > 1;
        if (side->visible) side->layout(side_r);
        float px = r.x + (side_w > 1 ? side_w : 8);
        panel = {px, r.y + TITLE_H, std::max(0.0f, r.r() - 8 - px), std::max(0.0f, r.h - TITLE_H - 8)};
        topbar->layout({panel.x, panel.y, panel.w, TOP_H});
        main = {panel.x, panel.y + TOP_H, panel.w, std::max(0.0f, panel.h - TOP_H)};
        stage->layout(main.inset(30, 22, 12, 1));
        if (cover) cover->layout(app.reveal_ >= 0 ? r : RectF{r.x, r.y + TITLE_H, r.w, r.h - TITLE_H});
    }

    float side_min_h() const { return 420; }

    Widget* frame_at(float x, float y) override {
        if (cover) return cover->frame_at(x, y);
        return Widget::frame_at(x, y);
    }

    void paint_app(Canvas& c) {
        paint_backdrop(c, rect);
        paint_glass(c, panel, 12, Glass::Panel);
        c.fill_rect({panel.x + 1, panel.y + TOP_H - 1, panel.w - 2, 1}, T().line);
    }

    void paint(Canvas& c) override {
        float rv = app.reveal_;
        if (rv >= 0 && !cover) return;
        if (rv < 0) {
            paint_app(c);
            paint_kids(c);
            return;
        }
        if (rv > 0.001f) {
            c.push_clip(App::reveal_rect(rect, rv));
            float near_by = 1 + 0.09f * (1 - rv) * (1 - rv) * (1 - rv);
            D2D1_MATRIX_3X2_F old;
            c.rt()->GetTransform(&old);
            c.rt()->SetTransform(D2D1::Matrix3x2F::Scale(near_by, near_by, D2D1::Point2F(rect.cx(), rect.cy())) * old);
            paint_app(c);
            cover->visible = false;
            paint_kids(c);
            cover->visible = true;
            c.rt()->SetTransform(old);
            c.pop_clip();
        }
        cover->paint(c);
    }
};

App::App(bool start_hidden) {
    gfx::corner_cap() = 3;
    cfg.load();
    sys_dark_ = system_dark();
    std::string cat = cfg.str("category");
    category = (cat == "songs" || cat == "wrapped" || cat == "roblox" || cat == "games" || cat == "tiktok" || cat == "facebook") ? cat : "songs";
    if (Json mh = cfg.get("menu_hidden"); mh.is_array())
        for (auto& x : mh.arr())
            if (x.is_string() && !x.as_str().empty()) menu_hidden_.insert(x.as_str());
    if (!cfg.get("rb_hidden_once").truthy()) {
        menu_hidden_.insert("cat:roblox");
    }
    if (is_hidden("cat:" + category))
        if (auto left = shown_cats(); !left.empty()) category = left.front();
    prev_cat_ = category;
    last_page["songs"] = cfg.str("page").empty() ? "now" : cfg.str("page");
    last_page["wrapped"] = cfg.str("wr_page").empty() ? "wr_overview" : cfg.str("wr_page");
    last_page["settings"] = "look";
    last_page["roblox"] = cfg.str("rb_page").empty() ? "rb_overview" : cfg.str("rb_page");
    last_page["games"] = cfg.str("gm_page").empty() ? "gm_free" : cfg.str("gm_page");
    last_page["tiktok"] = cfg.str("tt_page").empty() ? "tt_streak" : cfg.str("tt_page");
    last_page["facebook"] = cfg.str("fb_page").empty() ? "fb_photos" : cfg.str("fb_page");
    if (last_page["songs"] == "look" || last_page["songs"] == "general") last_page["songs"] = "now";
    load_saved_servers();
    init_vars();
    std::string th = v_theme.get();
    dark_ = th == "system" ? sys_dark_ : th != "light";
    compute_theme(dark_, accent_name);
    anim().enabled = v_anim.get();
    platform::allow_dark_menus(dark_);
    wr = std::make_unique<WrappedUi>(*this);
    rb = std::make_unique<RobloxUi>(*this);
    gm = std::make_unique<GamesUi>(*this);
    tt = std::make_unique<TikTokUi>(*this);
    fb = std::make_unique<FacebookUi>(*this);
    for (const char* c : {"wrapped", "roblox", "games", "tiktok", "facebook"}) gate(c);

    float sc = GetDpiForSystem() / 96.0f;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int w = std::min(static_cast<int>(1000 * sc), static_cast<int>(sw * 0.92));
    int h = std::min(static_cast<int>(700 * sc), static_cast<int>(sh * 0.86));
    int x = (sw - w) / 2, y = std::max(0, (sh - h) / 2 - static_cast<int>(20 * sc));
    int gw, gh, gx, gy;
    std::string geo = cfg.str("window");
    if (std::sscanf(geo.c_str(), "%dx%d%d%d", &gw, &gh, &gx, &gy) == 4 && gw > 200 && gh > 200) {
        RECT r{gx, gy, gx + gw, gy + gh};
        if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) {
            w = gw;
            h = gh;
            x = gx;
            y = gy;
        }
    }
    last_geo_ = geo;
    if (const char* pg = std::getenv("YOIZENTRA_PAGE")) {
        std::string k = pg;
        category = k.rfind("wr_", 0) == 0 ? "wrapped" : k.rfind("rb_", 0) == 0 ? "roblox" : k.rfind("gm_", 0) == 0 ? "games" : k.rfind("tt_", 0) == 0 ? "tiktok" : k.rfind("fb_", 0) == 0 ? "facebook" : (k == "look" || k == "general" || k == "feedback" || k == "accounts" || k == "cookies") ? "settings" : "songs";
        last_page[category] = k;
        v_cat.set_quiet(category);
    }
    create(category == "wrapped" ? L"Yoizentra Wrapped" : category == "roblox" ? L"Yoizentra Roblox" : category == "games" ? L"Yoizentra Games" : category == "tiktok" ? L"Yoizentra TikTok" : category == "facebook" ? L"Yoizentra Facebook" : L"Yoizentra", WS_OVERLAPPEDWINDOW, 0, x, y, w, h);
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    {
        std::lock_guard lk(state.m);
        state.log = "Ready";
        state.t0 = mono();
    }
    tray_ = std::make_unique<Tray>(Tray::Hooks{
        [this] { post([this] { show_window(); }); },
        [this] { post([this] { toggle(); }); },
        [this] { post([this] { media_cmd("toggle"); }); },
        [this] { post([this] { media_cmd("next"); }); },
        [this] { post([this] { media_cmd("prev"); }); },
        [this] { post([this] { v_overlay.set(!v_overlay.get()); }); },
        [this] { post([this] { quit(); }); },
        [this] { return running(); },
        [this] { return overlay_ != nullptr; },
    });
    if (!tray_->ok()) tray_.reset();
    clear_color = T().bg;
    build_ui();
    show_page(start_page(), false);

    media = std::make_unique<MediaThread>([this](const std::string& action, bool ok) {
        if (!ok)
            post([this, action] {
                toast(action == "seek" ? "Spotify didn't accept the jump."
                                       : "Spotify isn't responding. Is the desktop app open?",
                      glyph::WARN);
            });
    });

    watcher = std::make_unique<Watcher>(
        state, [this] { return running(); }, [this] { return watch_slow.load(); }, finder, cfg);
    watcher->start();
    name_thread("UI");
    if (!trim(v_sp.get()).empty()) after(2500, [this] { run_detached([this] { finder.check(); }); });
    if (v_overlay.get()) after(400, [this] { sync_overlay(); });
    if (!trim(v_dc.get()).empty()) profile_ = load_profile_cache();
    render_profile(true);
    load_profile();
    profile_poll();
    last_autosave_ = mono();
    if (!(start_hidden && tray_)) {
        bool intro = (v_intro.get() && v_anim.get() && !std::getenv("YOIZENTRA_PAGE")) || std::getenv("YOIZENTRA_INTRO");
        after(10, [this, intro] {
            if (intro) {
                intro_clear_ = true;
                reveal_ = 0;
            }
            auto cloak = [this](BOOL on) { DwmSetWindowAttribute(hwnd_, 13  , &on, sizeof on); };
            cloak(TRUE);
            show_window(false);
            if (intro) play_intro();
            else maybe_tutorial();
            paint_now();
            cloak(FALSE);
            if (std::getenv("YOIZENTRA_TUTORIAL")) after(200, [this] { show_tutorial(); });
        });
    }
    schedule_tick(33);
    if (std::getenv("YOIZENTRA_UPDATE_DEMO")) after(300, [this] { update_demo(); });
    if (!std::getenv("YOIZENTRA_OFFLINE")) after_update_start(std::wcsstr(GetCommandLineW(), L"--updated") != nullptr);
    if (cfg.flag("auto_share") && !trim(v_dc.get()).empty()) after(1200, [this] { toggle(); });
    {
        auto tick = std::make_shared<std::function<void()>>();
        *tick = [this, tick] {
            feedback_nudge_tick();
            after(60000, [tick] { (*tick)(); });
        };
        after(60000, [tick] { (*tick)(); });
        if (std::getenv("YOIZENTRA_NUDGE")) after(900, [this] { show_feedback_nudge(); });
    }
    wr->start();
    gm->start();
    tt->start();
    fb->start();
    rpc_start();
    if (const char* lg = std::getenv("YOIZENTRA_LOGIN"))
        after(600, [this, who = std::string(lg)] {
            if (who == "spotify") spotify_login();
            else if (who == "roblox") roblox_login();
            else if (who != "steam" && who != "epic" && who != "tiktok" && who != "facebook") discord_login();
        });
    if (std::getenv("YOIZENTRA_MENU")) after(600, [this] { if (brand_) accounts_menu(brand_->rect, false); });
    if (const char* tour = std::getenv("YOIZENTRA_TOUR")) {
        int ms = std::getenv("YOIZENTRA_TOUR_MS") ? std::atoi(std::getenv("YOIZENTRA_TOUR_MS")) : 2600;
        int at = 1500;
        for (auto& tok : split(tour, ",")) {
            std::string k = trim(tok);
            if (k.empty()) continue;
            bool glide = k.size() > 2 && k.substr(k.size() - 2) == ":s";
            if (glide) k.resize(k.size() - 2);
            after(at, [this, k, glide] {
                std::string cat = k.rfind("wr_", 0) == 0 ? "wrapped" : k.rfind("rb_", 0) == 0 ? "roblox" : k.rfind("gm_", 0) == 0 ? "games" : k.rfind("tt_", 0) == 0 ? "tiktok" : k.rfind("fb_", 0) == 0 ? "facebook" : (k == "look" || k == "general" || k == "feedback") ? "settings" : "songs";
                if (cat != category) {
                    last_page[cat] = k;
                    v_cat.set(cat);
                } else show_page(k);
                if (!glide) return;
                after(1300, [this, k] {
                    auto it = pages_.find(k);
                    if (it == pages_.end()) return;
                    auto* sv = it->second;
                    float end = sv->max_offset();
                    if (end <= 0) return;
                    static auto smooth = [](double t) { return t * t * (3 - 2 * t); };
                    int down = std::clamp(static_cast<int>(end * 4.5f), 1400, 3200);
                    anim().run("tour_glide", down, [sv, end](double t) { sv->scroll_to(end * static_cast<float>(t), false); },
                               [this, sv, end] {
                                   after(700, [this, sv, end] {
                                       anim().run("tour_glide", 900, [sv, end](double t) { sv->scroll_to(end * static_cast<float>(1 - t), false); },
                                                  nullptr, +smooth);
                                   });
                               },
                               +smooth);
                });
            });
            at += ms;
            if (glide) at += 4200;
        }
    }
    if (const char* rec = std::getenv("YOIZENTRA_REC")) {
        int fps = std::getenv("YOIZENTRA_REC_FPS") ? std::atoi(std::getenv("YOIZENTRA_REC_FPS")) : 20;
        auto loop = std::make_shared<std::function<void()>>();
        double t0 = mono();
        *loop = [this, loop, dir = widen(rec), t0, gap = 1000 / std::max(1, fps), n = 0]() mutable {
            wchar_t name[64];
            swprintf(name, 64, L"\\f%05d_%07d.raw", n++, static_cast<int>((mono() - t0) * 1000));
            static const double until = std::getenv("YOIZENTRA_REC_MS") ? std::atof(std::getenv("YOIZENTRA_REC_MS")) / 1000 : 1e9;
            if (mono() - t0 > until) return;
            double s = mono();
            dump_frame(dir + name);
            int spent = static_cast<int>((mono() - s) * 1000);
            after(std::max(1, gap - spent), [loop] { (*loop)(); });
        };
        after(1400, [loop] { (*loop)(); });
    }
}

App::~App() = default;

void App::post(std::function<void()> fn) {
    inbox_.put(std::move(fn));
    if (hwnd_) PostMessageW(hwnd_, WM_INBOX, 0, 0);
}

static std::counting_semaphore<6> g_pool(6);

void App::bg(std::function<void()> work) {
    std::thread([work = std::move(work)] {
        name_thread("job");
        g_pool.acquire();
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        try {
            work();
        } catch (...) {
        }
        CoUninitialize();
        g_pool.release();
    }).detach();
}

UINT_PTR App::after(int ms, std::function<void()> fn) {
    UINT_PTR id = ++next_timer_;
    if (id >= 7000 && id < 7100) id = next_timer_ = 7100;
    timers_[id] = std::move(fn);
    SetTimer(hwnd_, id, static_cast<UINT>(std::max(1, ms)), nullptr);
    return id;
}

void App::cancel(UINT_PTR& id) {
    if (id) {
        KillTimer(hwnd_, id);
        timers_.erase(id);
        id = 0;
    }
}

void App::init_vars() {
    auto& c = cfg;
    auto num = [&](const char* k) { return std::to_string(c.integer(k)); };
    v_sp.set_quiet(c.str("sp_dc"));
    v_dc.set_quiet(c.str("discord_token"));
    v_emoji.set_quiet(c.str("emoji"));
    v_lines.set_quiet(num("lines"));
    v_interval.set_quiet(num("interval"));
    v_shift.set_quiet(num("shift_ms"));
    std::string mode = c.str("mode");
    v_mode.set_quiet(mode == "rolling" || mode == "blocks" ? mode : "rolling");
    v_pause.set_quiet(c.flag("clear_on_pause"));
    v_fallback.set_quiet(c.flag("fallback"));
    v_brackets.set_quiet(c.flag("hide_brackets"));
    v_quotes.set_quiet(c.flag("hide_quotes"));
    std::string src = c.str("lyrics_source");
    v_src.set_quiet(src == "auto" || src == "lrclib" ? src : "auto");
    std::string th = c.str("theme");
    v_theme.set_quiet(th == "dark" || th == "light" || th == "system" ? th : "dark");
    v_anim.set_quiet(c.flag("animations"));
    v_intro.set_quiet(c.flag("intro"));
    v_intro_snd.set_quiet(c.flag("intro_sound"));
    v_rpc.set_quiet(c.flag("rpc"));
    v_rpc_detail.set_quiet(c.flag("rpc_detail"));
    v_rpc_btn.set_quiet(c.flag("rpc_button"));
    v_glass.set_quiet(c.flag("glass"));
    std::string bgc = c.str("bg_color");
    v_bg.set_quiet(bgc.size() == 7 && bgc[0] == '#' ? bgc : "");
    int op = c.get("glass_opacity").is_null() ? 60 : static_cast<int>(c.integer("glass_opacity"));
    v_opacity.set_quiet(std::to_string(std::clamp(op, 20, 100)));
    v_blur.set_quiet(c.get("glass_blur").is_null() ? true : c.flag("glass_blur"));
    bg_tint() = v_bg.get().empty() ? Color{0, 0, 0, 0} : Color::hex(v_bg.get().c_str());
    glass_alpha() = std::stoi(v_opacity.get()) / 100.0f;
    std::string cc = c.str("card_color");
    v_card_color.set_quiet(cc.size() == 7 && cc[0] == '#' ? cc : "");
    int cop = c.get("card_opacity").is_null() ? 100 : static_cast<int>(c.integer("card_opacity"));
    v_card_opacity.set_quiet(std::to_string(std::clamp(cop, 0, 100)));
    card_tint() = v_card_color.get().empty() ? Color{0, 0, 0, 0} : Color::hex(v_card_color.get().c_str());
    card_alpha() = std::clamp(cop, 0, 100) / 100.0f;
    v_tray.set_quiet(c.flag("close_to_tray"));
    v_auto.set_quiet(c.flag("auto_share"));
    v_boot.set_quiet(platform::get_autostart());
    if (v_boot.get() && !std::getenv("YOIZENTRA_NOACTIVATE")) {
        try {
            platform::set_autostart(true);
        } catch (...) {
        }
    }
    v_incog.set_quiet(c.flag("incognito"));
    std::string sv = c.str("stats_view");
    v_stats_view.set_quiet(sv == "original" || sv == "compact" ? sv : "original");
    v_wr_token.set_quiet(c.str("discord_token"));
    std::string days = c.get("wr_days").is_string() ? c.str("wr_days") : std::to_string(c.integer("wr_days"));
    v_wr_days.set_quiet(days == "30" || days == "90" || days == "365" || days == "0" ? days : "365");
    v_rb.set_quiet(c.str("roblox_cookie"));
    auto flag_on = [&](const char* k) { Json v = c.get(k); return v.is_null() ? true : v.truthy(); };
    v_gm_auto.set_quiet(flag_on("gm_auto"));
    v_gm_steam.set_quiet(flag_on("gm_steam"));
    v_gm_epic.set_quiet(flag_on("gm_epic"));
    v_gm_dlc.set_quiet(flag_on("gm_dlc"));
    v_gm_ping.set_quiet(c.flag("gm_ping"));
    v_gm_epic_app.set_quiet(flag_on("gm_epic_app"));
    {
        std::string gh = c.get("gm_hours").is_string() ? c.str("gm_hours") : std::to_string(c.integer("gm_hours"));
        v_gm_hours.set_quiet(gh == "1" || gh == "3" || gh == "6" || gh == "12" ? gh : "6");
    }
    v_gm_hook.set_quiet(c.str("gm_webhook"));
    std::string rdays = c.get("rb_days").is_string() ? c.str("rb_days") : std::to_string(c.integer("rb_days"));
    if (rdays == "0") rdays = "all";
    v_rb_days.set_quiet(rdays == "30" || rdays == "90" || rdays == "365" || rdays == "all" ? rdays : "365");
    Json wv = c.get("wr_voice");
    v_wr_voice.set_quiet(wv.is_null() ? true : wv.truthy());
    v_cat.set_quiet(category);
    std::string acc = c.str("accent");
    accent_name = "mono";
    for (auto& a : accents())
        if (acc == a.name) accent_name = acc;
    if (is_custom_accent(acc)) accent_name = acc;
    v_overlay.set_quiet(c.flag("overlay"));
    int ovs = static_cast<int>(c.integer("overlay_size"));
    v_ov_size.set_quiet(std::to_string(ovs ? ovs : 22));
    Json on = c.get("overlay_next");
    v_ov_next.set_quiet(on.is_null() ? true : on.truthy());
    ov_pos = c.get("overlay_pos").is_string() ? c.str("overlay_pos") : "";
    live.shift_ms = static_cast<double>(c.integer("shift_ms"));

    v_src.watch_forever([this] {
        cfg.set("lyrics_source", v_src.get());
        on_setting(false);
    });
    v_stats_view.watch_forever([this] {
        on_setting(false);
        after(280, [this] {
            if (built("stats") && stats_content_) {
                stats_content_->clear();
                fill_stats(stats_content_);
                update_stats_view();
                stats_content_->opacity = 0;
                Box* box = stats_content_;
                anim().run("stats_view", 300, [this, box](double k) {
                    if (stats_content_ == box) {
                        box->opacity = static_cast<float>(k);
                        box->invalidate();
                    }
                });
            }
        });
    });
    v_wr_days.watch_forever([this] { on_setting(false); });
    v_rb.watch_forever([this] {
        on_setting(false);
        gate("roblox");
    });
    v_rb_days.watch_forever([this] { on_setting(false); });
    for (BoolVar* b : {&v_gm_auto, &v_gm_steam, &v_gm_epic, &v_gm_dlc, &v_gm_ping, &v_gm_epic_app})
        b->watch_forever([this] {
            on_setting(false);
            btn_key_.clear();
        });
    v_gm_hours.watch_forever([this] {
        on_setting(false);
        btn_key_.clear();
    });
    v_gm_hook.watch_forever([this] { on_setting(false); });
    v_nav_search.watch_forever([this] { rebuild_sidebar(); });
    v_wr_voice.watch_forever([this] {
        on_setting(false);
        wr->voice_sync();
    });
    v_wr_token.watch_forever([this] { wr->voice_sync_soon(); });
    v_cat.watch_forever([this] {
        int n = ++cat_ticket_;
        after(110, [this, n] {
            if (n == cat_ticket_) on_category();
        });
    });
    v_overlay.watch_forever([this] {
        on_setting(false);
        sync_overlay();
    });
    auto ov_changed = [this] {
        on_setting(false);
        if (overlay_) overlay_->apply_size();
    };
    v_ov_size.watch_forever(ov_changed);
    v_ov_next.watch_forever(ov_changed);
    v_shift.watch_forever([this] {
        try {
            live.shift_ms = static_cast<double>(std::clamp(std::stoi(trim(v_shift.get())), -3000, 3000));
        } catch (...) {
            return;
        }
        on_setting(false);
    });
    for (StrVar* v : {&v_sp, &v_dc, &v_emoji, &v_lines, &v_interval, &v_mode})
        v->watch_forever([this] { on_setting(true); });
    for (BoolVar* v : {&v_pause, &v_fallback, &v_brackets, &v_quotes})
        v->watch_forever([this] { on_setting(true); });
    for (BoolVar* v : {&v_tray, &v_auto}) v->watch_forever([this] { on_setting(false); });
    v_glass.watch_forever([this] {
        on_setting(false);
        apply_glass();
    });
    v_blur.watch_forever([this] {
        on_setting(false);
        apply_glass();
    });
    v_bg.watch_forever([this] {
        bg_tint() = v_bg.get().empty() ? Color{0, 0, 0, 0} : Color::hex(v_bg.get().c_str());
        on_setting(false);
        retheme();
    });
    v_card_color.watch_forever([this] {
        card_tint() = v_card_color.get().empty() ? Color{0, 0, 0, 0} : Color::hex(v_card_color.get().c_str());
        on_setting(false);
        invalidate();
    });
    v_card_opacity.watch_forever([this] {
        try {
            card_alpha() = std::clamp(std::stoi(v_card_opacity.get()), 0, 100) / 100.0f;
        } catch (...) {
        }
        on_setting(false);
        invalidate();
    });
    v_opacity.watch_forever([this] {
        try {
            glass_alpha() = std::clamp(std::stoi(v_opacity.get()), 20, 100) / 100.0f;
        } catch (...) {
        }
        on_setting(false);
        invalidate();
    });
    v_anim.watch_forever([this] {
        anim().enabled = v_anim.get();
        on_setting(false);
    });
    v_intro.watch_forever([this] { on_setting(false); });
    v_intro_snd.watch_forever([this] { on_setting(false); });
    for (BoolVar* v : {&v_rpc, &v_rpc_detail, &v_rpc_btn})
        v->watch_forever([this] {
            on_setting(false);
            rpc_tick();
        });
    v_theme.watch_forever([this] {
        on_setting(false);
        retheme();
    });
    v_boot.watch_forever([this] { apply_boot(); });
    v_incog.watch_forever([this] {
        on_setting(false);
        render_profile(true);
    });
    v_dc.watch_forever([this] {
        gate("wrapped");
        cancel(profile_timer_);
        profile_timer_ = after(1500, [this] {
            profile_timer_ = 0;
            load_profile();
        });
    });
    v_sp.watch_forever([this] { cfg.set("sp_dc", trim(v_sp.get())); });
    v_brackets.watch_forever([this] { cfg.set("hide_brackets", v_brackets.get()); });
    v_quotes.watch_forever([this] { cfg.set("hide_quotes", v_quotes.get()); });
}

int App::ov_size() const {
    try {
        return std::clamp(std::stoi(trim(v_ov_size.get())), 12, 64);
    } catch (...) {
        int v = static_cast<int>(cfg.integer("overlay_size"));
        return v ? v : 24;
    }
}

int App::shift_ms() const {
    double v = live.shift_ms.load();
    return std::isnan(v) ? 0 : static_cast<int>(v);
}

bool App::collect(bool strict, Json& out) {
    auto num = [&](const StrVar& v, int lo, int hi, const char* key, bool& ok) -> int {
        try {
            size_t used = 0;
            std::string s = trim(v.get());
            int n = std::stoi(s, &used);
            if (used != s.size()) throw std::invalid_argument("x");
            return std::clamp(n, lo, hi);
        } catch (...) {
            ok = false;
            return static_cast<int>(cfg.integer(key));
        }
    };
    bool ok = true;
    int lines = num(v_lines, 1, 8, "lines", ok);
    int interval = num(v_interval, 1, 60, "interval", ok);
    int shift = num(v_shift, -3000, 3000, "shift_ms", ok);
    if (!ok && strict) {
        toast("Lines, interval and timing shift must be numbers.", glyph::WARN);
        show_page("status");
        return false;
    }
    std::string emoji = trim(fix_surrogates(v_emoji.get()));
    if (strict) {
        try {
            parse_emoji(emoji);
        } catch (const std::exception& e) {
            toast(e.what(), glyph::WARN, 5000);
            show_page("status");
            return false;
        }
    }
    WINDOWPLACEMENT wp{sizeof wp};
    GetWindowPlacement(hwnd_, &wp);
    bool zoomed = IsZoomed(hwnd_) ? true : IsIconic(hwnd_) || !IsWindowVisible(hwnd_) ? cfg.flag("zoomed") : false;
    Json c = Json::object();
    c["sp_dc"] = trim(v_sp.get());
    c["discord_token"] = trim(v_dc.get());
    c["interval"] = interval;
    c["shift_ms"] = shift;
    c["lines"] = lines;
    c["mode"] = v_mode.get();
    c["clear_on_pause"] = v_pause.get();
    c["fallback"] = v_fallback.get();
    c["hide_brackets"] = v_brackets.get();
    c["hide_quotes"] = v_quotes.get();
    c["emoji"] = emoji;
    c["theme"] = v_theme.get();
    c["accent"] = accent_name;
    c["animations"] = v_anim.get();
    c["intro"] = v_intro.get();
    c["intro_sound"] = v_intro_snd.get();
    c["rpc"] = v_rpc.get();
    c["rpc_detail"] = v_rpc_detail.get();
    c["rpc_button"] = v_rpc_btn.get();
    c["glass"] = v_glass.get();
    c["bg_color"] = v_bg.get();
    c["card_color"] = v_card_color.get();
    try {
        c["card_opacity"] = static_cast<int64_t>(std::stoi(v_card_opacity.get()));
    } catch (...) {
        c["card_opacity"] = static_cast<int64_t>(100);
    }
    try {
        c["glass_opacity"] = static_cast<int64_t>(std::stoi(v_opacity.get()));
    } catch (...) {
        c["glass_opacity"] = static_cast<int64_t>(60);
    }
    c["glass_blur"] = v_blur.get();
    c["close_to_tray"] = v_tray.get();
    c["auto_share"] = v_auto.get();
    c["incognito"] = v_incog.get();
    c["lyrics_source"] = v_src.get();
    c["overlay"] = v_overlay.get();
    c["overlay_size"] = ov_size();
    c["overlay_next"] = v_ov_next.get();
    c["overlay_pos"] = ov_pos;
    c["window"] = last_geo_;
    c["zoomed"] = zoomed;
    c["page"] = last_page["songs"].empty() ? "now" : last_page["songs"];
    c["stats_view"] = v_stats_view.get();
    c["category"] = category == "settings" ? prev_cat_ : category;
    c["wr_page"] = last_page["wrapped"].empty() ? "wr_overview" : last_page["wrapped"];
    int days = 365;
    try {
        days = std::stoi(v_wr_days.get());
    } catch (...) {
    }
    c["wr_days"] = days;
    Json hid = Json::array();
    for (auto& h : wr->hidden_sorted()) hid.push_back(h);
    c["wr_hidden"] = hid;
    Json mh = Json::array();
    for (auto& h : menu_hidden_) mh.push_back(h);
    c["menu_hidden"] = mh;
    c["rb_hidden_once"] = true;
    c["wr_voice"] = v_wr_voice.get();
    c["roblox_cookie"] = trim(v_rb.get());
    c["gm_page"] = last_page["games"].empty() ? "gm_free" : last_page["games"];
    c["tt_page"] = last_page["tiktok"].empty() ? "tt_streak" : last_page["tiktok"];
    c["fb_page"] = last_page["facebook"].empty() ? "fb_photos" : last_page["facebook"];
    c["gm_auto"] = v_gm_auto.get();
    c["gm_steam"] = v_gm_steam.get();
    c["gm_epic"] = v_gm_epic.get();
    c["gm_dlc"] = v_gm_dlc.get();
    c["gm_ping"] = v_gm_ping.get();
    c["gm_epic_app"] = v_gm_epic_app.get();
    try {
        c["gm_hours"] = std::stoi(v_gm_hours.get());
    } catch (...) {
        c["gm_hours"] = 6;
    }
    c["gm_webhook"] = trim(v_gm_hook.get());
    c["rb_page"] = last_page["roblox"].empty() ? "rb_overview" : last_page["roblox"];
    int rdays = 365;
    try {
        rdays = v_rb_days.get() == "all" ? 0 : std::stoi(v_rb_days.get());
    } catch (...) {
    }
    c["rb_days"] = rdays;
    Json all = cfg.snapshot();
    for (auto& [k, v] : c.items()) all[k] = v;
    out = all;
    return true;
}

void App::on_setting(bool affects_engine) {
    cancel(save_timer_);
    save_timer_ = after(500, [this] {
        save_timer_ = 0;
        save_now();
    });
    if (affects_engine && running() && !restart_hint_) {
        restart_hint_ = true;
        toast("Changes apply the next time you start sharing.");
    }
}

void App::save_now() {
    cancel(save_timer_);
    Json c;
    if (collect(false, c)) {
        cfg.assign(c);
        cfg.save();
    }
}

void App::apply_boot() {
    try {
        platform::set_autostart(v_boot.get());
        toast(v_boot.get() ? "Yoizentra will start with Windows." : "Removed from Windows startup.", glyph::CHECK);
    } catch (const std::exception& e) {
        toast(std::string("Couldn't change startup setting: ") + e.what(), glyph::WARN);
    }
}

gfx::Image::Ptr App::logo(int px, bool themed) {
    std::string key = std::to_string(px) + (themed && !dark_ ? "i" : "");
    auto it = logo_cache_.find(key);
    if (it != logo_cache_.end()) return it->second;
    auto img = gfx::Image::from_resource(L"LOGO", px);
    if (img && themed && !dark_) img = img->inverted_rgb();
    logo_cache_[key] = img;
    return img;
}

Label* App::label(Widget* parent, const std::string& text, const gfx::Font& f, Ink color, bool wrap) {
    return parent->add<Label>(text, f, std::move(color), wrap);
}

Label* App::eyebrow(Widget* parent, const std::string& text) {
    std::string up = text;
    for (auto& ch : up) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return label(parent, up, F().tiny, Ink(&Theme::muted));
}

void App::build_ui() {
    shell_ = set_root<Shell>(*this);
    Shell& s = *shell_;
    s.titlebar = s.add<Box>(Box::Row, 2);
    s.titlebar->cross = Align::Center;
    s.titlebar->add<Spacer>(12, TITLE_H);
    s.titlebar->add<IconButton>("\xEE\xA2\x9F"  , [this] { toggle_side(); }, Button::Ghost, 30);
    s.titlebar->add<Spacer>(6, 0);
    back_btn_ = s.titlebar->add<IconButton>("\xEE\x9D\xAB"  , [this] { go_hist(-1); }, Button::Ghost, 30);
    fwd_btn_ = s.titlebar->add<IconButton>("\xEE\x9D\xAC"  , [this] { go_hist(1); }, Button::Ghost, 30);
    s.titlebar->add<Spacer>(0, TITLE_H)->flex = 1;
    upd_btn_ = s.titlebar->add<Button>("Update", [this] { post([this] { show_update_prompt(false); }); },
                                       Button::Primary, glyph::SAVE, 28, -1, std::nullopt, 8);
    upd_btn_->margin.r = 6;
    upd_btn_->visible = false;
    auto* howto = s.titlebar->add<Button>("How to", [this] { post([this] { show_tutorial(); }); }, Button::Ghost,
                                          "\xEE\xA2\x97"  , 28, -1, std::nullopt, 8);
    howto->margin.r = 8;
    s.titlebar->add<TitleButton>(glyph::MIN, false, [this] { ShowWindow(hwnd_, SW_MINIMIZE); });
    auto* maxb = s.titlebar->add<TitleButton>(glyph::MAX, false,
                                               [this] { ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE); });
    maxb->tag = "max";
    s.titlebar->add<TitleButton>(glyph::CLOSE, true, [this] { on_close(); });

    s.side = s.add<Box>(Box::Col);
    Box* side = s.side;
    Box* br = ui::row(side, 4);
    br->cross = Align::Center;
    br->margin = Pad(12, 2, 12, 10);
    auto* brand = br->add<BrandButton>();
    brand->flex = 1;
    brand->click = [this](RectF r) { accounts_menu(r, false); };
    brand_ = brand;
    theme_btn_ = br->add<IconButton>(dark_ ? "\xEE\x9E\x93" : "\xEE\x9C\x88"  , [this] { v_theme.set(dark_ ? "light" : "dark"); },
                        Button::Ghost, 30);
    search_ = side->add<Field>(&v_nav_search, false);
    search_->fixed_w = -1;
    search_->fixed_h = 36;
    search_->box_h = 36;
    search_->box_r = 9;
    search_->icon = glyph::SEARCH;
    search_->badge = "Ctrl K";
    search_->placeholder = "Search";
    search_->margin = Pad(12, 0, 12, 12);
    auto* sv = side->add<ScrollView>();
    sv->flex = 1;
    sv->right_gap = 0;
    auto go = [this](const std::string& k) { nav_go(k); };
    nav_ = sv->body->add<Nav>(std::vector<NavItem>{}, go);
    nav_->margin = Pad(12, 0, 12, 10);
    nav2_ = side->add<Nav>(std::vector<NavItem>{}, go);
    nav2_->margin = Pad(12, 4, 12, 6);
    chip_ = side->add<ProfileChip>();
    chip_->margin = Pad(12, 2, 12, 12);

    s.topbar = s.add<Box>(Box::Row, 10);
    s.topbar->cross = Align::Center;
    s.topbar->pad = Pad(18, 0, 12, 0);
    top_ = s.topbar->add<TopTabs>();
    top_->flex = 1;
    dot_ = s.topbar->add<Painter>(14, 14, [this](Canvas& c, RectF rr) { draw_status_dot(c, rr); });
    Box* stx = s.topbar->add<Box>(Box::Col);
    stx->margin.r = 6;
    status_lbl_ = label(stx, "Stopped", F().bodyb);
    status_lbl_->states = true;
    log_lbl_ = label(stx, "", F().small, Ink(&Theme::muted));
    log_lbl_->max_width = 250;
    btn_ = s.topbar->add<Button>(category == "games" ? "Check now" : category == "tiktok" ? "Check stories" : category == "facebook" ? "Download now" : category == "wrapped" || category == "roblox" ? "Start scan" : "Start sharing",
                                 [this] { toggle_current(); }, Button::Primary, nullptr, 32, -1, std::nullopt, 8);

    s.stage = s.add<Stage>();
    stage_ = s.stage;
    rebuild_sidebar();
}

App::CatInfo App::cat_info(const std::string& c) {
    CatInfo ci;
    ci.key = c;
    auto own = [this](const wchar_t* file) -> gfx::Image::Ptr {
        if (auto im = gfx::Image::load_file((data_dir() / file).wstring()))
            if (auto sq = im->square()) {
                int px = std::max(8, static_cast<int>(16 * scale() + 0.5f));
                return sq->resized(px, px);
            }
        return nullptr;
    };
    if (c == "wrapped") {
        ci.label = "Discord";
        ci.shape = paint_discord_mark;
        ci.img = own(L"wrapped_icon.png");
    } else if (c == "roblox") {
        ci.label = "Roblox Wrapped";
        ci.shape = [](Canvas& cv, RectF r, Color col) { RobloxUi::paint_mark(cv, r, col); };
        ci.img = own(L"roblox_icon.png");
    } else if (c == "games") {
        ci.label = "Free Games";
        ci.shape = [](Canvas& cv, RectF r, Color col) { GamesUi::paint_mark(cv, r, col); };
    } else if (c == "tiktok") {
        ci.label = "TikTok";
        ci.shape = [](Canvas& cv, RectF r, Color col) { TikTokUi::paint_mark(cv, r, col); };
        ci.img = own(L"tiktok_icon.png");
    } else if (c == "facebook") {
        ci.label = "Facebook";
        ci.shape = [](Canvas& cv, RectF r, Color col) { FacebookUi::paint_mark(cv, r, col); };
        ci.img = own(L"facebook_icon.png");
    } else if (c == "settings") {
        ci.label = "Settings";
        ci.glyph = glyph::GEN;
    } else {
        ci.label = "Lyrics";
        ci.shape = paint_yoizentra_mark;
    }
    return ci;
}

std::vector<PageDef> App::pages_of(const std::string& c) const {
    if (c == "wrapped") return wr->page_list();
    if (c == "roblox") return rb->page_list();
    if (c == "games") return gm->page_list();
    if (c == "tiktok") return tt->page_list();
    if (c == "facebook") return fb->page_list();
    if (c == "settings") return settings_pages();
    return lyrics_pages();
}

std::string App::cat_of(const std::string& key) const {
    if (key == "look" || key == "general" || key == "feedback" || key == "accounts" || key == "cookies") return "settings";
    if (key.rfind("wr_", 0) == 0) return "wrapped";
    if (key.rfind("rb_", 0) == 0) return "roblox";
    if (key.rfind("gm_", 0) == 0) return "games";
    if (key.rfind("tt_", 0) == 0) return "tiktok";
    if (key.rfind("fb_", 0) == 0) return "facebook";
    return "songs";
}

void App::nav_go(const std::string& k) {
    if (k.rfind("cat:", 0) == 0) {
        std::string c = k.substr(4);
        if (c != category) v_cat.set(c);
        else show_page(start_page());
        return;
    }
    if (!v_nav_search.get().empty()) v_nav_search.set("");
    show_page_in(cat_of(k), k);
}

void App::rebuild_sidebar() {
    if (!nav_) return;
    std::string q = lower(trim(v_nav_search.get()));
    std::string here = category == "settings" ? prev_cat_ : category;
    static const char* const CATS[] = {"songs", "wrapped", "roblox", "games", "tiktok", "facebook"};
    std::vector<NavItem> items;
    if (q.empty()) {
        for (const char* c : CATS) {
            if (is_hidden(std::string("cat:") + c) && category != c) continue;
            CatInfo ci = cat_info(c);
            NavItem it;
            it.key = std::string("cat:") + c;
            it.label = ci.label;
            it.glyph = ci.glyph;
            it.img = ci.img;
            it.shape = ci.shape;
            it.active = category == c;
            if (std::string(c) == "games")
                if (int n = gm->badge()) it.badge = std::to_string(n);
            if (std::string(c) == "tiktok")
                if (int n = tt->badge()) it.badge = std::to_string(n);
            items.push_back(it);
        }
        std::vector<PageDef> pl;
        for (auto& p : pages_of(here))
            if (page_shown(p.key)) pl.push_back(p);
        if (pl.empty()) pl = pages_of(here);
        if (pl.empty() || pl.front().section.empty()) {
            NavItem h;
            h.header = true;
            h.label = cat_info(here).label;
            items.push_back(h);
        }
        std::string sec;
        for (auto& p : pl) {
            if (!p.section.empty() && p.section != sec) {
                sec = p.section;
                NavItem h;
                h.header = true;
                h.label = sec;
                items.push_back(h);
            }
            items.push_back({p.key, p.glyph, p.label});
        }
    } else {
        NavItem h;
        h.header = true;
        h.label = "Results";
        items.push_back(h);
        for (const char* c : {"songs", "wrapped", "roblox", "games", "tiktok", "facebook", "settings"}) {
            std::string cl = cat_info(c).label;
            if (is_hidden(std::string("cat:") + c)) continue;
            for (auto& p : pages_of(c))
                if (!is_hidden(p.key) && lower(p.label).find(q) != std::string::npos || lower(cl).find(q) != std::string::npos) {
                    NavItem it{p.key, p.glyph, p.label};
                    it.badge = std::string(c) == "wrapped" ? "Discord" : std::string(c) == "roblox" ? "Roblox" : std::string(c) == "games" ? "Games" : std::string(c) == "tiktok" ? "TikTok" : std::string(c) == "facebook" ? "Facebook" : std::string(c) == "settings" ? "Settings" : "Lyrics";
                    items.push_back(it);
                }
        }
        if (items.size() == 1) items[0].label = "No results";
    }
    nav_->items = items;
    std::vector<NavItem> set;
    NavItem sh;
    sh.header = true;
    sh.label = "Settings";
    set.push_back(sh);
    for (auto& p : settings_pages()) set.push_back({p.key, p.glyph, p.label});
    nav2_->items = set;
    bool in_set = category == "settings";
    nav_->select(in_set ? "" : page_, false);
    nav2_->select(in_set ? page_ : "", false);
    if (auto* b = dynamic_cast<BrandButton*>(brand_)) {
        b->img = logo(static_cast<int>(20 * scale() + 0.5f), true);
        b->invalidate();
    }
    update_side_profile();
    update_topbar();
    update_hidden_row();
    btn_key_.clear();
    nav_->relayout();
    nav2_->relayout();
}

void App::update_topbar() {
    if (!top_) return;
    CatInfo ci = cat_info(category);
    top_->cat = ci.label;
    top_->cat_glyph = ci.glyph;
    top_->cat_img = ci.img;
    top_->cat_shape = ci.shape;
    std::string pl;
    top_->page_glyph = nullptr;
    for (auto& p : page_list())
        if (p.key == page_) {
            pl = p.label;
            top_->page_glyph = p.glyph;
        }
    top_->set_page(pl);
    top_->invalidate();
    if (back_btn_) back_btn_->update_look(std::nullopt, std::nullopt, std::nullopt, hist_i_ > 0);
    if (fwd_btn_) fwd_btn_->update_look(std::nullopt, std::nullopt, std::nullopt, hist_i_ + 1 < static_cast<int>(hist_.size()));
}

void App::toggle_side() {
    side_open_ = !side_open_;
    shell_->side_w = side_open_ ? SIDE_W : 0;
    relayout();
    invalidate();
}

void App::go_hist(int d) {
    int ni = hist_i_ + d;
    if (ni < 0 || ni >= static_cast<int>(hist_.size())) return;
    hist_i_ = ni;
    auto [c, k] = hist_[ni];
    hist_nav_ = true;
    if (c != category) {
        last_page[c] = k;
        v_cat.set(c);
    } else {
        show_page(k);
    }
    hist_nav_ = false;
    update_topbar();
}

void App::accounts_menu(RectF anchor, bool up) {
    auto m = std::make_unique<AccountsMenu>(*this, anchor, up);
    AccountsMenu* raw = m.get();
    Box* p = raw->panel;
    eyebrow(p, "Accounts")->margin = Pad(2, 0, 0, 12);
    struct Acc {
        std::string name, who, desc;
        bool on;
        std::function<void(Canvas&, RectF, Color)> mark;
        std::function<void()> in, out;
    };
    const DiscordProfile* prof = (profile_ && profile_->error.empty()) ? &*profile_ : nullptr;
    std::string dname = prof ? (prof->name.empty() ? prof->username : prof->name) : "";
    if (v_incog.get() && !dname.empty()) dname = std::string(std::max<size_t>(3, u8len(dname)), '*');
    std::vector<Acc> list = {
        {"Discord", dname, "Puts your lyrics in your Discord status and reads your Discord Wrapped. Without it, lyrics only show here.",
         !trim(v_dc.get()).empty(), paint_discord_mark, [this] { discord_login(); }, [this] { discord_logout(); }},
        {"Spotify", "", "Spotify Premium: smooth status. Spotify Free: the status is sometimes late or too early.",
         !trim(v_sp.get()).empty(),
         paint_spotify,
         [this] { spotify_login(); },
         [this] {
             v_sp.set("");
             save_now();
             toast("Signed out of Spotify.", glyph::CHECK);
         }},
        {"Roblox", "", "Only for Roblox Wrapped. Nothing else needs it.", !trim(v_rb.get()).empty(),
         [](Canvas& c, RectF r, Color col) { RobloxUi::paint_mark(c, r, col); }, [this] { roblox_login(); },
         [this] {
             v_rb.set("");
             save_now();
             toast("Signed out of Roblox.", glyph::CHECK);
         }},
        {"Steam", gm->account_name(true), "Claims free Steam games and DLC for you. Without it, you only see what's free.",
         !gm->account_name(true).empty(), [](Canvas& c, RectF r, Color col) { GamesUi::paint_steam(c, r, col); },
         [this] { gm->sign_in(true); }, [this] { gm->sign_out(true); }},
        {"Epic Games", gm->account_name(false), "Claims Epic's free games for you. Without it, you only see what's free.",
         !gm->account_name(false).empty(), [](Canvas& c, RectF r, Color col) { GamesUi::paint_epic(c, r, col); },
         [this] { gm->sign_in(false); }, [this] { gm->sign_out(false); }},
        {"TikTok", tt->account_name(), "Keeps your streaks, downloads TikToks and saves the stories of people you pick.",
         !tt->account_name().empty(), [](Canvas& c, RectF r, Color col) { TikTokUi::paint_mark(c, r, col); },
         [this] { tt->sign_in(); }, [this] { tt->sign_out(); }},
        {"Facebook", fb->account_name(), "Saves the photos and videos from the Messenger chats you pick.",
         !fb->account_name().empty(), [](Canvas& c, RectF r, Color col) { FacebookUi::paint_mark(c, r, col); },
         [this] { fb->sign_in(); }, [this] { fb->sign_out(); }},
    };
    for (size_t i = 0; i < list.size(); ++i) {
        const Acc& a = list[i];
        if (i) p->add<Separator>()->margin = Pad(0, 12, 0, 12);
        Box* r = ui::row(p, 12);
        r->cross = Align::Start;
        auto mark = a.mark;
        r->add<Painter>(34, 34, [mark](Canvas& c, RectF rr) {
            c.fill_rrect(rr, 9, T().card2);
            c.stroke_rrect(rr.inset(0.5f), 8.5f, T().line);
            mark(c, rr.inset(9, 9, 9, 9), T().text);
        });
        Box* t = col(r);
        t->flex = 1;
        Box* top = ui::row(t, 8);
        top->cross = Align::Center;
        label(top, a.name, F().bodyb);
        std::string st = a.on ? (a.who.empty() || a.who == "Signed in" ? "Signed in" : a.who) : "Not signed in";
        label(top, st, F().small, a.on ? Ink(GREEN) : Ink(&Theme::faint))->flex = 1;
        label(t, a.desc, F().small, Ink(&Theme::muted), true)->margin.t = 3;
        auto fn = a.on ? a.out : a.in;
        auto* b = r->add<Button>(a.on ? "Sign out" : "Sign in", [raw, fn] { raw->close(fn); },
                                 a.on ? Button::Secondary : Button::Primary, nullptr, 28, -1, std::nullopt, 7);
        b->margin.t = 2;
    }
    p->add<Separator>()->margin = Pad(0, 12, 0, 10);
    auto* ck = p->add<Button>("Cookies", [raw, this] { raw->close([this] { show_page_in("settings", "cookies"); }); },
                              Button::Ghost, glyph::SHIELD, 32, -1, std::nullopt, 8);
    ck->fixed_w = -1;
    set_cover(std::move(m));
    raw->start();
    raw->focus();
}

void App::gate(const std::string& cat) {
    std::string sig;
    for (auto& p : pages_of(cat)) sig += p.key + ",";
    auto it = gate_sig_.find(cat);
    bool first = it == gate_sig_.end();
    if (!first && it->second == sig) return;
    gate_sig_[cat] = sig;
    if (first || !nav_) return;
    rebuild_sidebar();
    if (category == cat) {
        page_.clear();
        show_page(start_page(), false);
    }
}

std::vector<PageDef> App::page_list() const {
    if (category == "wrapped") return wr->page_list();
    if (category == "roblox") return rb->page_list();
    if (category == "games") return gm->page_list();
    if (category == "tiktok") return tt->page_list();
    if (category == "facebook") return fb->page_list();
    if (category == "settings") {
        auto l = settings_pages();
        l.push_back({"accounts", glyph::ACC, "Accounts"});
        l.push_back({"cookies", glyph::SHIELD, "Cookies"});
        return l;
    }
    return lyrics_pages();
}

std::string App::start_page() const {
    auto list = page_list();
    auto it = last_page.find(category);
    if (it != last_page.end())
        for (auto& p : list)
            if (p.key == it->second && !is_hidden(p.key)) return p.key;
    for (auto& p : list)
        if (!is_hidden(p.key)) return p.key;
    return list.front().key;
}

std::vector<std::string> App::shown_cats() const {
    std::vector<std::string> out;
    for (const char* c : {"songs", "wrapped", "roblox", "games", "tiktok", "facebook"})
        if (!is_hidden(std::string("cat:") + c)) out.push_back(c);
    return out;
}

std::vector<PageDef> App::menu_pages_of(const std::string& c) const {
    if (c == "wrapped") return wr->menu_pages();
    if (c == "roblox") return rb->menu_pages();
    if (c == "games") return gm->menu_pages();
    if (c == "tiktok") return tt->menu_pages();
    if (c == "facebook") return fb->menu_pages();
    return lyrics_pages();
}

void App::set_hidden(const std::string& key, bool hide) {
    if (hide == is_hidden(key)) return;
    if (hide) menu_hidden_.insert(key);
    else menu_hidden_.erase(key);
    after_menu_change();
}

void App::after_menu_change() {
    auto left = shown_cats();
    if (category != "settings" && is_hidden("cat:" + category)) v_cat.set(left.front());
    else if (category == "settings" && is_hidden("cat:" + prev_cat_)) prev_cat_ = left.front();
    else if (category != "settings" && is_hidden(page_)) show_page(start_page());
    rebuild_sidebar();
    on_setting(false);
}

void App::unhide_all() {
    if (menu_hidden_.empty()) return;
    menu_hidden_.clear();
    after_menu_change();
}

void App::update_hidden_row() {
    if (hidden_lbl_) {
        size_t n = menu_hidden_.size();
        hidden_lbl_->set_text(n == 0 ? "Everything is shown." : n == 1 ? "1 hidden." : std::to_string(n) + " hidden.");
    }
    if (unhide_btn_ && unhide_btn_->visible != !menu_hidden_.empty()) {
        unhide_btn_->visible = !menu_hidden_.empty();
        unhide_btn_->relayout();
    }
    menu_sync_ = true;
    for (auto& r : menu_rows_) {
        bool on = !is_hidden(r->key);
        if (r->shown->get() != on) r->shown->set(on);
        if (!r->cat.empty()) {
            bool part_on = !is_hidden("cat:" + r->cat);
            if (r->tg && r->tg->enabled != part_on) {
                r->tg->enabled = part_on;
                r->tg->invalidate();
            }
            float op = part_on ? 1.0f : 0.45f;
            if (r->row && r->row->opacity != op) {
                r->row->opacity = op;
                r->row->invalidate();
            }
        }
    }
    menu_sync_ = false;
}

void App::set_menu_edit(bool on) {
    menu_editing_ = on;
    if (menu_tree_) {
        menu_tree_->visible = on;
        menu_tree_->relayout();
    }
    if (edit_btn_)
        edit_btn_->update_look(on ? "Done" : "Edit", on ? Button::Primary : Button::Secondary,
                               on ? std::string(glyph::CHECK) : std::string("\xEE\x9C\x8F"));
}

void App::menu_editor(Box* card) {
    Box* top = ui::row(card, 10);
    top->cross = Align::Center;
    Box* left = col(top);
    left->flex = 1;
    label(left, "Parts and pages", F().bodyb);
    hidden_lbl_ = label(left, "", F().small, Ink(&Theme::muted), true);
    hidden_lbl_->margin.t = 2;
    unhide_btn_ = top->add<Button>("Show all", [this] { post([this] { unhide_all(); }); }, Button::Ghost, glyph::EYE, 32);
    edit_btn_ = top->add<Button>("Edit", [this] { post([this] { set_menu_edit(!menu_editing_); }); }, Button::Secondary,
                                 "\xEE\x9C\x8F"  , 32);

    menu_tree_ = col(card);
    menu_tree_->margin.t = 14;
    menu_rows_.clear();
    auto add_row = [this](Box* parent, const std::string& key, const std::string& cat, const std::string& text,
                          std::function<void(Canvas&, RectF)> icon, bool part) {
        auto me = std::make_unique<MenuEdit>();
        me->key = key;
        me->cat = cat;
        me->shown = std::make_unique<BoolVar>(!is_hidden(key));
        Box* r = ui::row(parent, 12);
        r->cross = Align::Center;
        r->margin = part ? Pad(0, 6, 0, 4) : Pad(30, 2, 0, 2);
        r->add<Painter>(18, 18, std::move(icon));
        auto* l = label(r, text, part ? F().bodyb : F().body, part ? Ink(&Theme::text) : Ink(&Theme::muted));
        l->flex = 1;
        me->tg = r->add<Toggle>(me->shown.get());
        me->row = r;
        MenuEdit* raw = me.get();
        me->shown->watch_forever([this, raw] {
            if (menu_sync_) return;
            bool on = raw->shown->get();
            bool part = raw->cat.empty();
            int left = 0;
            if (part) left = static_cast<int>(shown_cats().size());
            else
                for (auto& p : menu_pages_of(raw->cat)) left += is_hidden(p.key) ? 0 : 1;
            if (!on && left <= 1) {
                post([this] { update_hidden_row(); });
                toast(part ? "One part has to stay." : "One page has to stay.", glyph::INFO);
                return;
            }
            post([this, raw, on] { set_hidden(raw->key, !on); });
        });
        menu_rows_.push_back(std::move(me));
    };
    bool first = true;
    for (const char* c : {"songs", "wrapped", "roblox", "games", "tiktok", "facebook"}) {
        if (!first) {
            auto* line = menu_tree_->add<Separator>();
            line->margin = Pad(0, 8, 0, 8);
        }
        first = false;
        CatInfo ci = cat_info(c);
        add_row(menu_tree_, std::string("cat:") + c, "", ci.label, [ci](Canvas& cv, RectF r) {
            RectF ib{r.x + 1, r.y + 1, 16, 16};
            if (ci.img) cv.image(*ci.img, ib, 1.0f, 4);
            else if (ci.shape) ci.shape(cv, ib, T().text);
            else if (ci.glyph) cv.text(ci.glyph, F().icon_s, r, T().text, HAlign::Center, VAlign::Middle);
        }, true);
        for (auto& p : menu_pages_of(c)) {
            const char* g = p.glyph;
            add_row(menu_tree_, p.key, c, p.label, [g](Canvas& cv, RectF r) {
                if (g) cv.text(g, F().icon_s, r, T().muted, HAlign::Center, VAlign::Middle);
            }, false);
        }
    }
    set_menu_edit(menu_editing_);
    update_hidden_row();
}

Box* App::stage_page(const std::string& key) {
    auto it = pages_.find(key);
    if (it != pages_.end()) return it->second->body;
    auto* sv = stage_->add<ScrollView>();
    sv->visible = false;
    sv->tag = key;
    pages_[key] = sv;
    return sv->body;
}

void App::ensure_page(const std::string& key) {
    if (built_.count(key)) return;
    built_.insert(key);
    Box* p = stage_page(key);
    building_ = key;
    if (key == "now") page_now(p);
    else if (key == "stats") page_stats(p);
    else if (key == "accounts") page_accounts(p);
    else if (key == "cookies") page_cookies(p);
    else if (key == "status") page_status(p);
    else if (key == "lyrics") page_lyrics(p);
    else if (key == "look") page_look(p);
    else if (key == "feedback") page_feedback(p);
    else if (key == "general") page_general(p);
    else if (key.rfind("rb_", 0) == 0) rb->build_page(key, p);
    else if (key.rfind("gm_", 0) == 0) gm->build_page(key, p);
    else if (key.rfind("tt_", 0) == 0) tt->build_page(key, p);
    else if (key.rfind("fb_", 0) == 0) fb->build_page(key, p);
    else wr->build_page(key, p);
    building_.clear();
    if (key == "now") {
        art_ver_shown_ = -1;
        profile_shown_.clear();
        render_profile(true);
    }
}

void App::show_page(const std::string& key_in, bool animate) {
    auto list = page_list();
    auto idx = [&](const std::string& k) {
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].key == k) return static_cast<int>(i);
        return -1;
    };
    std::string key = idx(key_in) >= 0 ? key_in : start_page();
    if (key == page_ && pages_.count(key) && pages_[key]->visible) return;
    int d = (idx(page_) < 0 || idx(key) >= idx(page_)) ? 1 : -1;
    for (auto& [k, sv] : pages_) {
        sv->visible = false;
        for (auto& kid : sv->body->kids()) {
            kid->opacity = 1;
            kid->rise = 0;
        }
    }
    ensure_page(key);
    if (category == "wrapped") wr->on_show(key);
    if (category == "roblox") rb->on_show(key);
    if (category == "games") gm->on_show(key);
    if (category == "tiktok") tt->on_show(key);
    if (category == "facebook") fb->on_show(key);
    bool changed = !page_.empty() && page_ != key;
    page_ = key;
    last_page[category] = key;
    if (changed) on_setting(false);
    bool in_set = category == "settings";
    nav_->select(in_set ? "" : key, animate);
    nav2_->select(in_set ? key : "", animate);
    if (!hist_nav_) {
        std::pair<std::string, std::string> e{category, key};
        if (hist_i_ < 0 || hist_[hist_i_] != e) {
            hist_.resize(hist_i_ + 1);
            hist_.push_back(e);
            if (hist_.size() > 100) hist_.erase(hist_.begin());
            hist_i_ = static_cast<int>(hist_.size()) - 1;
        }
    }
    update_topbar();
    pages_[key]->visible = true;
    stage_->relayout();
    float off = 22.0f * d;
    if (animate && anim().enabled) {
        stage_->slide = off;
        Box* body = pages_[key]->body;
        int n = 0;
        for (auto& kid : body->kids())
            if (kid->visible && n++ < 10) {
                kid->opacity = 0;
                kid->rise = 14;
            }
        anim().run("page", 300, [this, off](double t) {
            stage_->slide = off * static_cast<float>(1 - t);
            stage_->invalidate();
            refresh_hover();
        });
        anim().run("pagein", 520, [this, key](double t) {
            auto it = pages_.find(key);
            if (it == pages_.end()) return;
            double ms = t * 520;
            int i = 0;
            for (auto& kid : it->second->body->kids()) {
                if (!kid->visible) continue;
                double k = std::clamp((ms - i * 45.0) / 240.0, 0.0, 1.0);
                kid->opacity = t >= 1 ? 1.0f : static_cast<float>(ease_out(k));
                kid->rise = t >= 1 ? 0.0f : 14.0f * static_cast<float>(1 - ease_out(k));
                if (++i >= 10) break;
            }
            stage_->invalidate();
        }, nullptr, [](double x) { return x; });
    } else {
        stage_->slide = 0;
    }
    if (page_ == "now") play_shown_ = ov_shown_ = -1;
}

Widget* App::row(Box* parent, const std::string& title, const std::string& desc, std::unique_ptr<Widget> ctrl,
                 bool sep) {
    if (sep) {
        auto* line = parent->add<Separator>();
        line->margin = Pad(0, 14, 0, 14);
    }
    Box* r = ui::row(parent, 18);
    r->cross = Align::Center;
    Box* left = col(r);
    left->flex = 1;
    label(left, title, F().bodyb);
    if (!desc.empty()) {
        auto* d = label(left, desc, F().small, Ink(&Theme::muted), true);
        d->margin.t = 2;
    }
    return r->adopt(std::move(ctrl));
}

void App::section(Box* p, const std::string& text) {
    std::string t = text;
    if (!t.empty()) t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0])));
    auto* l = label(p, t, with_size(F().tiny, 9.5f), Ink(&Theme::muted));
    l->margin = Pad(2, 20, 0, 10);
}

void App::header(Box* p, const std::string& key, const std::string& title, const std::string& sub) {
    (void)key;
    Box* h = col(p);
    h->margin.b = 22;
    label(h, title, F().h1);
    auto* d = label(h, sub, F().body, Ink(&Theme::muted), true);
    d->margin.t = 4;
}

void App::set_cover(std::unique_ptr<Widget> w) {
    remove_cover();
    shell_->cover = shell_->adopt(std::move(w));
    relayout();
}

void App::remove_cover() {
    if (!shell_ || !shell_->cover) return;
    Widget* c = shell_->cover;
    shell_->cover = nullptr;
    Window::forget(c);
    shell_->detach(c);
    relayout();
}

bool App::has_cover() const { return shell_ && shell_->cover; }

void App::update_side_profile() {
    if (!chip_) return;
    const DiscordProfile* prof = (profile_ && profile_->error.empty()) ? &*profile_ : nullptr;
    bool has_token = !trim(v_dc.get()).empty();
    bool incog = v_incog.get();
    std::string key = (prof ? prof->name + "\x01" + prof->username + "\x01" + prof->avatar_key +
                                  std::to_string(prof->avatar.size())
                            : "-") +
                      (has_token ? "t" : "") + (incog ? "i" : "") + std::to_string(scale());
    if (key == chip_key_) return;
    chip_key_ = key;
    chip_->logged = has_token;
    chip_->img.reset();
    if (prof) {
        std::string name = prof->name.empty() ? prof->username : prof->name, user = prof->username;
        if (incog) {
            name = std::string(std::max<size_t>(3, u8len(name)), '*');
            user = std::string(std::max<size_t>(3, u8len(user)), '*');
        }
        chip_->name = name;
        chip_->sub = user.empty() ? "Discord" : "@" + user;
        if (!incog && !prof->avatar.empty())
            if (auto img = gfx::Image::decode(prof->avatar))
                if (auto sq = img->square()) {
                    int px = std::max(8, static_cast<int>(40 * scale() + 0.5f));
                    chip_->img = sq->resized(px, px);
                }
    } else if (has_token) {
        chip_->name = "Discord";
        chip_->sub = "Connecting\xE2\x80\xA6";
    } else {
        chip_->name = "Not logged in";
        chip_->sub = "Click Yoizentra at the top";
    }
    chip_->invalidate();
}

void App::show_page_in(const std::string& cat, const std::string& key) {
    if (category != cat) {
        last_page[cat] = key;
        v_cat.set(cat);
    }
    show_page(key);
}

void App::discord_logout() {
    if (running() && category == "songs") toggle();
    v_dc.set("");
    profile_.reset();
    save_profile_cache(std::nullopt);
    render_profile(true);
    toast("Logged out of Discord on this PC.", glyph::CHECK);
}

void App::retheme() { apply_theme(true); }

void App::apply_theme(bool animate) {
    std::string th = v_theme.get();
    bool dark = th == "system" ? system_dark() : th != "light";
    Theme from = T();
    Theme to = make_theme(dark, accent_name);
    bool dark_changed = dark != dark_;
    dark_ = dark;
    if (theme_btn_) theme_btn_->update_look(std::nullopt, std::nullopt, std::string(dark ? "\xEE\x9E\x93" : "\xEE\x9C\x88"));
    logo_cache_.clear();
    rebuild_sidebar();
    platform::allow_dark_menus(dark);
    if (art_data_ || art_color_) render_art(art_data_);
    if (animate && anim().enabled && IsWindowVisible(hwnd_)) {
        anim().run("theme", 420, [this, from, to](double k) {
            set_theme(blend_theme(from, to, k));
            clear_color = v_glass.get() || intro_clear_ ? Color{0, 0, 0, 0} : T().bg;
            invalidate();
        });
    } else {
        set_theme(to);
        clear_color = v_glass.get() || intro_clear_ ? Color{0, 0, 0, 0} : to.bg;
        invalidate();
    }
    (void)dark_changed;
    wr->on_theme();
    rb->on_theme();
    gm->on_theme();
    tt->on_theme();
    fb->on_theme();
    style_frame();
}

void App::style_frame() {
    std::string key = std::string(dark_ ? "d" : "l") + accent_name;
    if (key != frame_key_) {
        frame_key_ = key;
        style_frame_now();
    }
    apply_glass();
}

void App::style_frame_now() {
    if (intro_clear_) return;
    BOOL dark = dark_ ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20  , &dark, sizeof dark);
    int corner = 2;
    DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof corner);
    COLORREF border = make_theme(dark_, accent_name).line.colorref();
    DwmSetWindowAttribute(hwnd_, 34  , &border, sizeof border);
    MARGINS m{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(hwnd_, &m);
}

void App::apply_glass() {
    bool on = v_glass.get(), blur = v_blur.get();
    static int applied = -1;
    int want = intro_clear_ ? 3 : on ? (blur ? 2 : 1) : 0;
    if (applied == want) return;
    bool was_intro = applied == 3;
    applied = want;
    if (want == 3) {
        platform::set_window_blur(hwnd_, true, false);
        int pol = 2;
        DwmSetWindowAttribute(hwnd_, 2  , &pol, sizeof pol);
        COLORREF none = 0xFFFFFFFE;
        DwmSetWindowAttribute(hwnd_, 34, &none, sizeof none);
        MARGINS zero{0, 0, 0, 0};
        DwmExtendFrameIntoClientArea(hwnd_, &zero);
        set_transparent(true);
        clear_color = Color{0, 0, 0, 0};
        invalidate();
        return;
    }
    if (was_intro) {
        int pol = 0;
        DwmSetWindowAttribute(hwnd_, 2, &pol, sizeof pol);
        style_frame_now();
        if (!on) platform::set_window_blur(hwnd_, false, false);
    }
    platform::set_window_blur(hwnd_, on, blur);
    set_transparent(on);
    glass_see_through() = on ? 1.0f : 0.0f;
    clear_color = on ? Color{0, 0, 0, 0} : T().bg;
    invalidate();
}

void App::on_category() {
    std::string nw = v_cat.get();
    if (nw == category || (nw != "songs" && nw != "wrapped" && nw != "roblox" && nw != "games" && nw != "tiktok" && nw != "facebook" && nw != "settings")) return;
    if (category != "settings") prev_cat_ = category;
    category = nw;
    SetWindowTextW(hwnd_, nw == "wrapped" ? L"Yoizentra Wrapped" : nw == "roblox" ? L"Yoizentra Roblox" : nw == "games" ? L"Yoizentra Games" : nw == "tiktok" ? L"Yoizentra TikTok" : nw == "facebook" ? L"Yoizentra Facebook" : L"Yoizentra");
    on_setting(false);
    rebuild_sidebar();
    page_.clear();
    show_page(start_page(), false);
    if (anim().enabled) {
        anim().cancel("cat");
        stage_->opacity = 0;
        anim().run("cat", 260, [this](double k) {
            stage_->opacity = static_cast<float>(k);
            invalidate();
        });
    }
    if (nw == "wrapped") wr->on_enter_category();
}

void App::maybe_tutorial() {
    if (cfg.flag("tutorial_seen") || std::getenv("YOIZENTRA_PAGE") || std::getenv("YOIZENTRA_NOACTIVATE")) return;
    after(600, [this] {
        if (!cfg.flag("tutorial_seen") && IsWindowVisible(hwnd_)) show_tutorial();
    });
}

void App::show_window(bool fade) {
    bool was_hidden = !IsWindowVisible(hwnd_) || IsIconic(hwnd_);
    style_frame();
    if (was_hidden) {
        fade = fade && anim().enabled;
        if (fade) {
            SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(hwnd_, 0, 0, LWA_ALPHA);
        }
        static bool zoom_restored = false;
        static bool quiet = std::getenv("YOIZENTRA_NOACTIVATE") != nullptr;
        if (!zoom_restored && cfg.flag("zoomed")) ShowWindow(hwnd_, SW_SHOWMAXIMIZED);
        else ShowWindow(hwnd_, quiet ? SW_SHOWNOACTIVATE : IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
        zoom_restored = true;
        if (fade) {
            anim().run("fade", 260, [this](double t) {
                SetLayeredWindowAttributes(hwnd_, 0, static_cast<BYTE>(255 * t), LWA_ALPHA);
                if (t >= 1)
                    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & ~WS_EX_LAYERED);
            });
        }
    }
    if (!std::getenv("YOIZENTRA_NOACTIVATE")) SetForegroundWindow(hwnd_);
    hidden_flag = false;
    set_background(false);
    schedule_tick(15);
}

void App::hide_window() {
    save_now();
    stats.save();
    store.save();
    auto done = [this] {
        ShowWindow(hwnd_, SW_HIDE);
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        release_target();
        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
    };
    if (anim().enabled) {
        SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_LAYERED);
        anim().run(
            "fade", 160,
            [this](double t) { SetLayeredWindowAttributes(hwnd_, 0, static_cast<BYTE>(255 * (1 - t)), LWA_ALPHA); },
            done);
    } else {
        done();
    }
    if (tray_ && !tray_hint_) {
        tray_hint_ = true;
        tray_->notify("Still running in the tray. Right-click the icon to quit.", "Yoizentra");
    }
}

void App::on_close() {
    if (tray_ && v_tray.get()) hide_window();
    else quit();
}

void App::quit() {
    if (quitting_) return;
    quitting_ = true;
    save_now();
    if (running()) {
        engine->stop();
        for (int i = 0; i < 60 && engine->alive(); ++i) sleep_s(0.1);
    }
    wr->shutdown();
    rb->shutdown();
    gm->shutdown();
    tt->shutdown();
    fb->shutdown();
    save_now();
    stats.save(true);
    store.save();
    finder.close();
    overlay_.reset();
    tray_.reset();
    ShowWindow(hwnd_, SW_HIDE);
    PostQuitMessage(0);
}

void App::save_geometry() {
    if (IsZoomed(hwnd_) || IsIconic(hwnd_) || !IsWindowVisible(hwnd_)) return;
    RECT r;
    GetWindowRect(hwnd_, &r);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%dx%d+%d+%d", static_cast<int>(r.right - r.left), static_cast<int>(r.bottom - r.top),
                  static_cast<int>(r.left), static_cast<int>(r.top));
    if (last_geo_ != buf) {
        last_geo_ = buf;
        on_setting(false);
    }
}

LRESULT App::handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == platform::show_request_message()) {
        show_window();
        return 0;
    }
    switch (msg) {
    case WM_NCCALCSIZE:
        if (!wp) {
            auto* r = reinterpret_cast<RECT*>(lp);
            LONG top = r->top;
            DefWindowProcW(hwnd_, msg, wp, lp);
            r->top = top;
            return 0;
        } else {
            if (IsZoomed(hwnd_)) {
                auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                UINT dpi = GetDpiForWindow(hwnd_);
                int frame = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                int frame_y = GetSystemMetricsForDpi(SM_CYFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                p->rgrc[0].left += frame;
                p->rgrc[0].right -= frame;
                p->rgrc[0].top += frame_y;
                p->rgrc[0].bottom -= frame_y;
            }
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd_, &pt);
        float x = dip(pt.x), y = dip(pt.y);
        if (!IsZoomed(hwnd_) && !intro_clear_) {
            SizeF cs = client();
            const float E = 6;
            bool l = x < E, r = x >= cs.w - E, t = y < E, b = y >= cs.h - E;
            if (t && l) return HTTOPLEFT;
            if (t && r) return HTTOPRIGHT;
            if (b && l) return HTBOTTOMLEFT;
            if (b && r) return HTBOTTOMRIGHT;
            if (l) return HTLEFT;
            if (r) return HTRIGHT;
            if (t) return HTTOP;
            if (b) return HTBOTTOM;
        }
        if (root() && shell_ && !shell_->cover && y < TITLE_H) {
            Widget* w = root()->hit(x, y);
            if (!w || !w->wants_mouse()) return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_ACTIVATE:
        style_frame();
        if (LOWORD(wp) != WA_INACTIVE && mono() - profile_at_ > 60 && !trim(v_dc.get()).empty()) load_profile();
        break;
    case WM_NCACTIVATE:
        return DefWindowProcW(hwnd_, msg, wp, -1);
    case WM_SETTEXT:
    case WM_SETICON: {
        LONG_PTR st = GetWindowLongPtrW(hwnd_, GWL_STYLE);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, st & ~WS_VISIBLE);
        LRESULT r = DefWindowProcW(hwnd_, msg, wp, lp);
        SetWindowLongPtrW(hwnd_, GWL_STYLE, st);
        return r;
    }
    case WM_GETMINMAXINFO: {
        auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
        float sc = scale();
        int sh = GetSystemMetrics(SM_CYSCREEN), sw = GetSystemMetrics(SM_CXSCREEN);
        int need = shell_ ? static_cast<int>((shell_->side_min_h() + TITLE_H) * sc) : 0;
        mm->ptMinTrackSize.x = std::min(static_cast<int>(860 * sc), sw);
        mm->ptMinTrackSize.y = std::max(std::min(static_cast<int>(560 * sc), sh), need);
        return 0;
    }
    case WM_SIZE:
    case WM_MOVE: {
        LRESULT r = msg == WM_SIZE ? Window::handle(msg, wp, lp) : 0;
        if (msg == WM_SIZE && wp != SIZE_MINIMIZED && background_) {
            set_background(false);
            schedule_tick(15);
        }
        if (shell_) {
            for (auto& k : shell_->titlebar->kids())
                if (k->tag == "max") static_cast<TitleButton*>(k.get())->glyph = IsZoomed(hwnd_) ? glyph::RESTORE : glyph::MAX;
        }
        save_geometry();
        if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
            static int last_zoom = -1;
            int z = IsZoomed(hwnd_) ? 1 : 0;
            if (z != last_zoom) {
                last_zoom = z;
                on_setting(false);
            }
        }
        return r;
    }
    case WM_CLOSE:
        on_close();
        return 0;
    case WM_INBOX: {
        int n = 0;
        while (auto fn = inbox_.try_get()) {
            (*fn)();
            if (++n > 200) {
                PostMessageW(hwnd_, WM_INBOX, 0, 0);
                break;
            }
        }
        return 0;
    }
    case WM_TIMER: {
        auto it = timers_.find(wp);
        if (it != timers_.end()) {
            KillTimer(hwnd_, wp);
            auto fn = std::move(it->second);
            timers_.erase(it);
            fn();
            return 0;
        }
        if (wp == 1) {
            KillTimer(hwnd_, 1);
            tick_timer_ = 0;
            tick();
            return 0;
        }
        break;
    }
    case WM_SETTINGCHANGE:
        if (lp && std::wstring(reinterpret_cast<const wchar_t*>(lp)) == L"ImmersiveColorSet" &&
            v_theme.get() == "system" && system_dark() != dark_)
            retheme();
        break;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wp) quit();
        return 0;
    }
    return Window::handle(msg, wp, lp);
}

bool App::on_shortcut(unsigned vk, bool ctrl, bool, bool alt) {
    if (!ctrl || alt) return false;
    bool typing = focus_widget() && focus_widget()->focusable();
    if (vk >= '1' && vk <= '9') {
        auto list = page_list();
        size_t i = vk - '1';
        if (i < list.size()) show_page(list[i].key);
        return true;
    }
    switch (vk) {
    case VK_RETURN: toggle_current(); return true;
    case VK_SPACE:
        if (typing) return false;
        media_cmd("toggle");
        return true;
    case VK_RIGHT:
        if (typing) return false;
        media_cmd("next");
        return true;
    case VK_LEFT:
        if (typing) return false;
        media_cmd("prev");
        return true;
    case 'L': v_overlay.set(!v_overlay.get()); return true;
    case 'K':
        if (search_ && shell_ && shell_->side_w > 1) search_->focus();
        return true;
    }
    return false;
}

void App::on_wheel_unused(float delta) {
    auto it = pages_.find(page_);
    if (it != pages_.end()) it->second->scroll(delta);
}

void App::toast(const std::string& text, const char* icon, int ms) {
    close_toast(true);
    toast_.text = text;
    toast_.icon = icon;
    toast_.on = true;
    float start = 70 + 22, end = 0;
    toast_.y = start;
    anim().run("toast", 340, [this, start, end](double k) {
        toast_.y = start + (end - start) * static_cast<float>(k);
        invalidate();
    });
    toast_timer_ = after(ms, [this] {
        toast_timer_ = 0;
        close_toast();
    });
    toast_.shake = 0;
    if (icon == glyph::WARN && anim().enabled)
        after(300, [this] {
            anim().run("toast_shake", 460, [this](double t) {
                toast_.shake = t >= 1 ? 0.0f : static_cast<float>(std::sin(t * 3.14159265 * 6) * 7 * (1 - t));
                invalidate();
            });
        });
}

void App::close_toast(bool now) {
    cancel(toast_timer_);
    if (!toast_.on) return;
    anim().cancel("toast");
    if (now) {
        toast_.on = false;
        invalidate();
        return;
    }
    float start = toast_.y, end = 92;
    anim().run(
        "toast_out", 260,
        [this, start, end](double k) {
            toast_.y = start + (end - start) * static_cast<float>(k);
            invalidate();
        },
        [this] {
            toast_.on = false;
            invalidate();
        });
}

void App::after_paint(Canvas& c) {
    if (!toast_.on || !shell_) return;
    const Theme& t = T();
    RectF m = shell_->main;
    float maxw = 460;
    float tw = gfx::measure(toast_.text, F().body).w;
    float W = std::min(maxw, tw + 64);
    gfx::TextLayout tl;
    tl.set(toast_.text, F().body, W - 64, true);
    float H = std::max(46.0f, tl.size().h + 26);
    float x = m.x + (m.w - W) / 2 + toast_.shake;
    float y = m.b() - 22 - H + toast_.y;
    c.fill_rrect({x, y, W, H}, 12, t.toast);
    if (dark_) c.stroke_rrect({x + 0.5f, y + 0.5f, W - 1, H - 1}, 11.5f, t.line);
    c.text(toast_.icon ? toast_.icon : glyph::INFO, F().icon_s, {x + 12, y + 1, 20, H}, t.toast_fg, HAlign::Center,
           VAlign::Middle);
    c.layout(tl, x + 46, y + (H - tl.size().h) / 2, t.toast_fg);
}

void App::toggle_current() {
    if (category == "wrapped") wr->toggle();
    else if (category == "roblox") rb->toggle();
    else if (category == "games") gm->toggle();
    else if (category == "tiktok") tt->toggle();
    else if (category == "facebook") fb->toggle();
    else toggle();
}

void App::toggle() {
    if (running()) {
        engine->stop();
        return;
    }
    Json c;
    if (!collect(true, c)) return;
    if (c.get_str("discord_token").empty()) {
        toast("Add your Discord token first.", glyph::WARN);
        show_page_in("settings", "accounts");
        return;
    }
    cfg.assign(c);
    cfg.save();
    restart_hint_ = false;
    auto own = std::make_shared<Config>();
    own->assign(c);
    engine = std::make_shared<Engine>(own, state, stats, store, live, finder);
    engine->start();
}

void App::media_cmd(const std::string& action, double arg) {
    double now = mono();
    {
        std::lock_guard lk(state.m);
        if (!state.title.empty()) {
            double pos = state.pos + (state.playing ? now - state.t0 : 0.0);
            if (action == "toggle") {
                state.playing = !state.playing;
                state.pos = pos;
                state.t0 = now;
            } else if (action == "seek") {
                state.pos = std::max(0.0, arg);
                state.t0 = now;
            }
        }
    }
    media->send(action, arg);
    schedule_tick(15);
}

void App::sync_overlay() {
    bool want = v_overlay.get();
    if (want && !overlay_) {
        overlay_ = std::make_unique<Overlay>(Overlay::Hooks{
            [this] { return ov_size(); },
            [this] { return v_ov_next.get(); },
            [this] { return ov_pos; },
            [this](const std::string& p) {
                ov_pos = p;
                on_setting(false);
            },
            [this](int s) { v_ov_size.set(std::to_string(s)); },
            [this] { v_ov_next.set(!v_ov_next.get()); },
            [this] { show_window(); },
            [this] { post([this] { v_overlay.set(false); }); },
        });
        schedule_tick(15);
    } else if (!want && overlay_) {
        overlay_.reset();
    }
}

bool App::overlay_update() {
    if (!overlay_) return false;
    std::string title, artist;
    LyricsPtr lyr;
    double pos, t0, dur;
    bool playing;
    {
        std::lock_guard lk(state.m);
        title = state.title;
        artist = state.artist;
        lyr = state.lyr;
        pos = state.pos;
        t0 = state.t0;
        dur = state.dur;
        playing = state.playing;
    }
    std::string cur, nxt;
    if (!title.empty()) {
        double p = pos + (playing ? mono() - t0 : 0.0);
        if (dur > 0) p = std::min(p, dur);
        if (lyr) {
            Composed cp = compose(*lyr, p * 1000 + shift_ms(), 1, "rolling");
            cur = cp.text.value_or("");
            nxt = cp.next;
        } else {
            cur = artist + " \xC2\xB7 " + title;
        }
    }
    overlay_->render(cur, nxt, !playing);
    return true;
}

void App::schedule_tick(int ms) {
    if (quitting_) return;
    if (tick_timer_ && ms >= tick_ms_) return;
    tick_ms_ = ms;
    tick_timer_ = ms >= 1000 ? SetCoalescableTimer(hwnd_, 1, static_cast<UINT>(ms), nullptr, static_cast<ULONG>(ms / 4))
                             : SetTimer(hwnd_, 1, static_cast<UINT>(ms), nullptr);
}

void App::set_background(bool on) {
    if (on == background_) return;
    background_ = on;
    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pt.StateMask = on ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt);
    SetPriorityClass(GetCurrentProcess(), on ? BELOW_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
    watch_slow = on;
    if (on) release_target();
    if (!on && watcher) watcher->wake();
}

void App::tick() {
    if (quitting_) return;
    bool hidden = !IsWindowVisible(hwnd_) || IsIconic(hwnd_);
    hidden_flag = hidden;
    set_background(hidden && !overlay_);
    bool busy = update_view(hidden);
    int delay = hidden ? 3000 : (busy ? 33 : 150);
    if (overlay_update()) delay = std::min(delay, 50);
    double now = mono();
    if (now - last_autosave_ > 15) {
        last_autosave_ = now;
        run_detached([this] {
            stats.save();
            store.save();
        });
    }
    schedule_tick(delay);
}

std::string App::emoji_preview() const {
    std::string raw = trim(fix_surrogates(v_emoji.get()));
    if (raw.empty()) return "";
    std::string name;
    if (match_custom_emoji(raw, &name)) return ":" + name + ":  ";
    if (raw.size() > 2 && raw.front() == ':' && raw.back() == ':') {
        std::string code = lower(raw.substr(1, raw.size() - 2));
        for (auto& [k, v] : emoji_shortcodes())
            if (k == code) return v + "  ";
    }
    return raw + "  ";
}

void App::draw_status_dot(Canvas& c, RectF r) {
    const std::string& st = dot_status_;
    Color col = st == "running" ? GREEN : st == "starting" ? AMBER : st == "error" ? DANGER : T().faint;
    float cx = r.cx(), cy = r.cy();
    if ((st == "running" || st == "starting") && anim().enabled) {
        float ph = static_cast<float>(std::fmod(mono() * 0.8, 1.0));
        float rr = 3.5f + 5 * ph;
        c.stroke_ellipse(cx, cy, rr, rr, mix(col, T().card, ph), 1.5f);
    }
    c.fill_ellipse(cx, cy, 3.5f, 3.5f, col);
}

void App::update_tray(const std::string& status_name) {
    if (!tray_) return;
    std::string tip = "Yoizentra \xC2\xB7 " + status_name;
    {
        std::lock_guard lk(state.m);
        if (!state.title.empty()) tip += "\n" + state.artist + " \xC2\xB7 " + state.title;
    }
    tray_->set_tip(u8_head(tip, 120));
}

bool App::update_view(bool hidden) {
    if (btn_) {
        bool show = !(category == "wrapped" && (trim(v_dc.get()).empty() || page_ == "wr_save" || page_ == "wr_delete")) && !(category == "roblox" && trim(v_rb.get()).empty()) &&
                    !(category == "games" && gm->account_name(true).empty() && gm->account_name(false).empty()) &&
                    !(category == "tiktok" && tt->account_name().empty()) &&
                    !(category == "facebook" && fb->account_name().empty());
        if (btn_->visible != show) {
            btn_->visible = show;
            if (btn_->parent()) btn_->parent()->relayout();
        }
    }
    if (category == "wrapped") return wr->update_view(hidden);
    if (category == "roblox") return rb->update_view(hidden);
    if (category == "games") return gm->update_view(hidden);
    if (category == "tiktok") return tt->update_view(hidden);
    if (category == "facebook") return fb->update_view(hidden);
    std::string status, log, title, artist, sent, lyr_src, lyr_note;
    double pos, t0, dur;
    bool playing;
    int art_ver;
    std::shared_ptr<const std::string> art;
    LyricsPtr lyr;
    {
        std::lock_guard lk(state.m);
        status = state.status;
        log = state.log;
        title = state.title;
        artist = state.artist;
        sent = state.sent;
        lyr_src = state.lyr_src;
        lyr_note = state.lyr_note;
        pos = state.pos;
        t0 = state.t0;
        dur = state.dur;
        playing = state.playing;
        art_ver = state.art_ver;
        art = state.art;
        lyr = state.lyr;
    }
    double now = mono();
    bool run = running();
    bool stopping = run && engine->stopping();
    if (!(run || status == "error")) status = "idle";

    std::string key = std::string(run ? "1" : "0") + (stopping ? "1" : "0");
    if (key != btn_key_) {
        btn_key_ = key;
        if (stopping) btn_->update_look("Stopping\xE2\x80\xA6", Button::Secondary, "", false);
        else if (run) btn_->update_look("Stop sharing", Button::Danger, "", true);
        else btn_->update_look("Start sharing", Button::Primary, "", true);
    }
    static const std::map<std::string, std::string> names = {
        {"idle", "Stopped"}, {"starting", "Connecting\xE2\x80\xA6"}, {"running", "Live"}, {"error", "Error"}};
    std::string sname = names.count(status) ? names.at(status) : "Stopped";
    if (finder.state() == "expired" && finder.mode() == "auto") {
        if (!sp_warned_) {
            sp_warned_ = true;
            toast("Spotify rejected your sp_dc cookie, so lyrics come from LRCLIB for now. Paste a fresh one in "
                  "Accounts.",
                  glyph::WARN, 7000);
        }
    } else {
        sp_warned_ = false;
    }
    if (page_ == "lyrics" && built("lyrics")) update_src_status();
    update_tray(sname);
    if (hidden) return false;
    status_lbl_->set_text(sname);
    log_lbl_->set_text(log);
    if (dot_status_ != status || status == "running" || status == "starting") {
        dot_status_ = status;
        dot_->invalidate();
    }
    bool busy = (status == "running" || status == "starting") && anim().enabled;
    if (built("now") && art_ver != art_ver_shown_) {
        art_ver_shown_ = art_ver;
        render_art(art);
    }
    if (page_ == "stats" && now >= stats_next_) {
        stats_next_ = now + 1.0;
        update_stats_view();
    }
    if (page_ != "now") return busy;
    render_profile();

    double p = pos + (playing ? now - t0 : 0.0);
    if (dur > 0) p = std::min(p, dur);
    if (!title.empty()) {
        title_lbl_->set_text(title);
        artist_lbl_->set_text(artist);
        play_lbl_->set_text(playing ? "PLAYING ON SPOTIFY" : "PAUSED");
        play_lbl_->color = playing ? Ink([this] { return np_color(); }) : Ink(&Theme::muted);
    } else {
        title_lbl_->set_text("Nothing playing");
        artist_lbl_->set_text("Play something in the Spotify desktop app.");
        play_lbl_->set_text("SPOTIFY");
        play_lbl_->color = Ink(&Theme::muted);
    }
    t_left_->set_text(fmt_time(p));
    t_right_->set_text(fmt_time(dur));
    bool pl = playing && !title.empty();
    eq_playing_ = pl;
    eq_->invalidate();
    float bp = dur > 0 ? static_cast<float>(p / dur) : 0.0f;
    if (std::fabs(bp - bar_p_) > 0.0005f) {
        bar_p_ = bp;
        bar_->invalidate();
    }
    if (play_shown_ != (pl ? 1 : 0)) {
        play_shown_ = pl ? 1 : 0;
        play_btn_->update_look(std::nullopt, std::nullopt, std::string(pl ? glyph::PAUSE_M : glyph::PLAY_M));
    }
    int ov_on = overlay_ ? 1 : 0;
    if (ov_shown_ != ov_on) {
        ov_shown_ = ov_on;
        ov_btn_->update_look(std::nullopt, ov_on ? Button::Primary : Button::Chip);
    }
    std::string note = !title.empty() ? (!lyr_note.empty() ? lyr_note : (lyr ? "" : "Loading lyrics\xE2\x80\xA6"))
                                      : "Play something in the Spotify app and its lyrics show up here.";
    lyr_view_->set_lyrics(lyr, note);
    if (lyr) lyr_view_->update_pos(p * 1000 + shift_ms());
    bool moving = lyr_view_->step();
    src_lbl_->set_text(lyr_src.empty() ? "" : "via " + lyr_src);
    int sh = shift_ms();
    sync_lbl_->set_text(sh ? (sh > 0 ? "+" : "") + std::to_string(sh) + " ms" : "in sync");
    if (run && !sent.empty()) {
        dc_lbl_->set_text(emoji_preview() + sent);
        dc_lbl_->color = Ink(&Theme::text);
    } else if (run) {
        dc_lbl_->set_text("Waiting for the next line\xE2\x80\xA6");
        dc_lbl_->color = Ink(&Theme::muted);
    } else {
        dc_lbl_->set_text("Your status appears here once you start sharing.");
        dc_lbl_->color = Ink(&Theme::muted);
    }
    dc_lbl_->invalidate();
    return busy || moving || (pl && anim().enabled);
}

}
