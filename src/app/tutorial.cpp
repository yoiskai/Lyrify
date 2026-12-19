#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"
#include "core/app_info.h"
#include "core/timeutil.h"

namespace ly::app {

namespace {

double clamp01(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
double seg(double t, double a, double b) { return clamp01((t - a) / (b - a)); }
float eo(double x) { return static_cast<float>(ease_out(clamp01(x))); }
float eio(double x) {
    x = clamp01(x);
    return static_cast<float>(x < 0.5 ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3) / 2);
}
Color ink(float a) { return T().text.with_alpha(a); }

void pointer(Canvas& c, float x, float y, float a) {
    const char* d = "M0 0 L0 16 L4.4 12.2 L7.3 18.8 L9.9 17.7 L7.1 11.2 L12.8 11.2 Z";
    Color dark = T().bg;
    dark.a = a;
    c.fill_svg(d, 13, 19, {x - 1.2f, y - 1.2f, 16, 22.5f}, dark);
    c.fill_svg(d, 13, 19, {x, y, 13.6f, 19.9f}, Color{1, 1, 1, a});
}

void ripple(Canvas& c, float x, float y, double p) {
    if (p <= 0 || p >= 1) return;
    float r = 6 + 22 * eo(p);
    c.stroke_ellipse(x, y, r, r, ink(0.55f * (1 - static_cast<float>(p))), 2);
}

struct GStep {
    const char* eyebrow;
    const char* title;
    const char* body;
    int art;
    std::vector<std::pair<std::string, std::string>> rows;
    const char* button = "";
    const char* result = "";
};

#define GL(cp) ([] { static char b[4]; unsigned v = cp; b[0] = char(0xE0 | (v >> 12)); b[1] = char(0x80 | ((v >> 6) & 0x3F)); b[2] = char(0x80 | (v & 0x3F)); return std::string(b, 3); }())

const std::vector<GStep>* guide_for(const std::string& cat) {
    static const std::map<std::string, std::vector<GStep>> g = {
        {"wrapped",
         {{"DISCORD", "Discord, for fun", "Your Discord Wrapped, a cleanup for your own messages, and a saver for anyone's avatar and banner. Everything stays on your PC.", 0,
           {{GL(0xE80F), "Overview"}, {GL(0xE716), "People"}, {GL(0xE720), "Voice"}, {GL(0xE74D), "Delete messages"}, {GL(0xE896), "Save profile"}}},
          {"STEP 1 OF 3", "Log in with Discord", "Click Yoizentra at the top left and log in. The Discord pages use the same login as the lyrics, so you only do it once.", 1,
           {{"Discord", "Not logged in"}}, "Log in", "Logged in"},
          {"STEP 2 OF 3", "Make your Wrapped", "Open Get started and press Start scan. Yoizentra reads your messages and calls once, then keeps counting voice time by itself. A big account takes a while.", 1,
           {{"Your Discord year", "Messages, calls, servers, emoji"}}, "Start scan", "Scanned 12,480 messages"},
          {"STEP 3 OF 3", "Look around", "Each page shows a part of your year: who you talk to, how long you sat on voice, your servers, your words. Profiles keeps old names and avatars.", 0,
           {{GL(0xE716), "People"}, {GL(0xE720), "Voice"}, {GL(0xE774), "Servers"}, {GL(0xE76E), "Emoji & words"}, {GL(0xE81C), "Profiles"}}},
          {"EXTRAS", "Clean up and save", "Delete messages removes your own messages from a chat you pick. Save profile downloads anyone's avatar and banner in full size.", 1,
           {{"Save profile", "Paste a user ID or a name"}}, "Save", "Avatar and banner saved"},
          {"DONE", "You're all set", "Open this guide again any time with How to at the top.", 3, {}}}},
        {"roblox",
         {{"ROBLOX WRAPPED", "Your year on Roblox", "What you played, what you spent and earned, your friends and your profile, as one story.", 0,
           {{GL(0xE80F), "Overview"}, {GL(0xE774), "Games"}, {GL(0xE8C7), "Robux"}, {GL(0xE716), "Friends"}, {GL(0xE77B), "Profile"}}},
          {"STEP 1 OF 2", "Sign in to Roblox", "Open Get started and sign in on Roblox's own page in the window that opens. Yoizentra only reads your account, it never buys or changes anything.", 1,
           {{"Roblox", "Not signed in"}}, "Sign in", "Signed in"},
          {"STEP 2 OF 2", "Scan your year", "Press Start scan. Yoizentra goes through your games, purchases, sales and friends. When it's done, the pages fill in.", 1,
           {{"Roblox Wrapped", "Games, Robux, friends"}}, "Start scan", "Your year is ready"},
          {"TIP", "Scan again later", "Scan keeps the last result. Run it again in a few weeks to see what changed.", 0,
           {{GL(0xE721), "Scan"}, {GL(0xE823), "Last scan: today"}}},
          {"DONE", "You're all set", "Open this guide again any time with How to at the top.", 3, {}}}},
        {"games",
         {{"FREE GAMES", "Free games, by themselves", "Yoizentra watches Steam and Epic Games for games that are free to keep, and claims them for you.", 0,
           {{GL(0xE8EC), "Free now"}, {GL(0xE73E), "Claimed"}, {GL(0xE895), "Auto claim"}}},
          {"STEP 1 OF 3", "Sign in to the stores", "Open Accounts and sign in to Steam, Epic Games or both, in their own windows. You stay signed in.", 1,
           {{"Steam and Epic Games", "Not signed in"}}, "Sign in", "Both stores ready"},
          {"STEP 2 OF 3", "Turn on Auto claim", "Pick the stores and Yoizentra checks every day in the background. New free games are claimed without you doing anything.", 2,
           {{"Auto claim", "Checks once a day"}, {"Steam", "Free-to-keep games"}, {"Epic Games", "The weekly free games"}}},
          {"STEP 3 OF 3", "Or claim right now", "Check now looks for free games at once. Everything Yoizentra gets lands in Claimed, with the store it came from.", 1,
           {{"Free now", "2 games free to keep"}}, "Check now", "Claimed 2 games"},
          {"IF IT GETS STUCK", "When a store wants you", "Sometimes Epic asks for a click or a check. Yoizentra opens the window then. Claimed it yourself? Press I got it and it counts too.", 1,
           {{"Old Castle", "Epic Games wants a check"}}, "I got it", "Added to Claimed"},
          {"DONE", "You're all set", "Free games land in your library by themselves now. Open this guide again any time with How to at the top.", 3, {}}}},
        {"tiktok",
         {{"TIKTOK", "TikTok helpers", "Keeps your streaks going, saves stories and videos, and can clean up your likes and reposts.", 0,
           {{GL(0xE945), "Streaks"}, {GL(0xE714), "Stories"}, {GL(0xE896), "Download"}, {GL(0xEB51), "Likes"}, {GL(0xE8EE), "Reposts"}}},
          {"STEP 1 OF 3", "Sign in to TikTok", "Open Account and sign in on TikTok's own page. Yoizentra uses that window for everything after.", 1,
           {{"TikTok", "Not signed in"}}, "Sign in", "Signed in"},
          {"STEP 2 OF 3", "Keep your streaks", "Pick the friends and Yoizentra sends them a message every day before the streak runs out.", 2,
           {{"Streak saver", "Sends one message a day"}, {"Alex", "12 days"}, {"Sam", "48 days"}}},
          {"STEP 3 OF 3", "Save videos and stories", "Paste a link in Download, or turn on Stories to save the stories of people you follow as they come.", 1,
           {{"Download", "tiktok.com/@someone/video/..."}}, "Download", "Video saved"},
          {"EXTRAS", "Clean up", "Likes and Reposts remove all of yours in one go. It takes a while for a lot of them, so leave it running.", 1,
           {{"Likes", "1,204 liked videos"}}, "Remove all", "Removed 1,204 likes"},
          {"DONE", "You're all set", "Open this guide again any time with How to at the top.", 3, {}}}},
        {"facebook",
         {{"FACEBOOK", "Messenger photos, saved", "Yoizentra saves the photos and videos sent in the Messenger chats you pick, to a folder on your PC.", 0,
           {{GL(0xE722), "Chat photos"}, {GL(0xE713), "Settings"}, {GL(0xE77B), "Account"}}},
          {"STEP 1 OF 4", "Sign in to Facebook", "Open Account and sign in on Facebook's own page. You stay signed in.", 1,
           {{"Facebook", "Not signed in"}}, "Sign in", "Signed in"},
          {"STEP 2 OF 4", "Pick your chats", "In Chat photos press Pick from chats and choose who to save. Or turn on Every chat in Settings and new chats are added by themselves.", 1,
           {{"Add another chat", "Your Messenger chats"}}, "Pick from chats", "Jordan added"},
          {"STEP 3 OF 4", "Save your chat PIN", "Encrypted chats need your Messenger PIN. Type it once in Settings: Yoizentra enters it when Facebook asks. It's saved encrypted, for your Windows account only.", 1,
           {{"Chat PIN", "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2"}}, "Save", "PIN saved"},
          {"STEP 4 OF 4", "Let it run", "Turn on Save new photos by itself and pick how often. Only photos they sent skips what you sent yourself.", 2,
           {{"Save new photos by itself", "Every 15 min"}, {"Only photos they sent", "Skips your own"}, {"Videos too", "Up to 45 MB each"}}},
          {"DONE", "You're all set", "Save all gets a whole chat right now. Open this guide again any time with How to at the top.", 3, {}}}},
    };
    auto it = g.find(cat);
    return it == g.end() ? nullptr : &it->second;
}

const char* LINES[] = {"Here comes the chorus, line by line", "Every word lands right on the beat",
                       "Your friends see what you hear"};

}

class Tutorial : public Widget {
public:
    Tutorial(App& a, const std::string& cat) : app_(a) {
        guide_ = guide_for(cat);
        if (guide_) {
            last_ = static_cast<int>(guide_->size()) - 1;
            mine_ = a.cat_info(cat);
        }
        if (const char* s = std::getenv("YOIZENTRA_TUTORIAL")) {
            step_ = std::clamp(std::atoi(s), 0, last_);
            hold_ = 2.2;
        }
        back_ = add<Button>("Back", [this] { app_.post([this] { go(step_ - 1); }); }, Button::Ghost, nullptr, 36);
        next_ = add<Button>("Next", [this] { app_.post([this] { go(step_ + 1); }); }, Button::Primary, nullptr, 36, 110);
        close_ = add<IconButton>(glyph::CLOSE, [this] { app_.post([this] { close(); }); }, Button::Ghost, 30);
        for (const char* k : {"wrapped", "roblox", "games", "tiktok", "facebook"}) extras_.push_back(a.cat_info(k));
        mark_ = a.logo(static_cast<int>(64 * a.scale() + 0.5f), true);
        sync_buttons();
    }
    ~Tutorial() override { app_.cancel(timer_); }

    void start() {
        t0_ = shown_at_ = mono();
        frame();
    }

    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    bool on_key(unsigned vk, bool, bool) override {
        if (vk == VK_ESCAPE) app_.post([this] { close(); });
        else if (vk == VK_RIGHT || vk == VK_RETURN) app_.post([this] { go(step_ + 1); });
        else if (vk == VK_LEFT) app_.post([this] { go(step_ - 1); });
        return true;
    }
    void on_move(const MouseEv& e) override {
        int h = tile_at(e.x, e.y);
        if (h != hot_) {
            hot_ = h;
            invalidate();
        }
    }
    Cursor cursor() const override { return hot_ >= 0 ? Cursor::Hand : Cursor::Arrow; }
    void on_leave() override { hot_ = -1; }
    void on_up(const MouseEv& e, bool inside) override {
        if (!inside) return;
        int t = tile_at(e.x, e.y);
        if (t >= 0) {
            static const char* keys[] = {"wrapped", "roblox", "games", "tiktok", "facebook"};
            std::string k = keys[t];
            App* a = &app_;
            app_.post([this, a, k] {
                close();
                a->v_cat.set(k);
            });
        } else if (!card_.contains(e.x, e.y)) {
            app_.post([this] { close(); });
        }
    }

    void layout(RectF r) override {
        rect = r;
        float w = std::min(620.0f, r.w - 32), h = std::min(496.0f, r.h - 24);
        card_ = {std::round(r.cx() - w / 2), std::round(r.cy() - h / 2), w, h};
        float by = card_.b() - 24 - 36;
        SizeF ns = next_->measure(200), bs = back_->measure(200);
        next_->layout({card_.r() - 24 - ns.w, by, ns.w, 36});
        back_->layout({next_->rect.x - 8 - bs.w, by, bs.w, 36});
        close_->layout({card_.r() - 12 - 30, card_.y + 12, 30, 30});
    }

    void paint(Canvas& c) override {
        double now = hold_ >= 0 ? 0 : mono() - t0_;
        float in = hold_ >= 0 ? 1 : eo(now / 0.32);
        Color dim = T().bg;
        dim.a = 0.74f * in;
        c.fill_rect(rect, dim);
        c.push_layer(rect, 0, in);
        float lift = 14 * (1 - in);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Translation(0, lift));
        c.blob(card_.cx(), card_.b() - 10, card_.w * 0.55f, Color{0, 0, 0, 0.35f});
        c.fill_rrect(card_, 18, T().card);
        c.stroke_rrect(card_.inset(0.5f, 0.5f, 0.5f, 0.5f), 18, T().line, 1);

        double ts = hold_ >= 0 ? hold_ : mono() - shown_at_;
        float sw = eo(ts / 0.38);
        c.push_clip(card_);
        if (sw < 1 && prev_ >= 0) paint_step(c, prev_, 99, (1 - sw), -dir_ * 40 * sw);
        paint_step(c, step_, ts, sw, dir_ * 40 * (1 - sw));
        c.pop_clip();

        float dx = card_.x + 24, dy = card_.b() - 24 - 18;
        for (int i = 0; i <= last_; ++i) {
            bool on = i == step_;
            float w = on ? 22.0f : 7.0f;
            c.fill_rrect({dx, dy - 3.5f, w, 7}, 3.5f, ink(on ? 0.85f : 0.2f));
            dx += w + 6;
        }
        paint_kids(c);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Identity());
        c.pop_layer();
    }

private:
    int last_ = 6;
    const std::vector<GStep>* guide_ = nullptr;
    App::CatInfo mine_;
    App& app_;
    Button *back_ = nullptr, *next_ = nullptr;
    IconButton* close_ = nullptr;
    std::vector<App::CatInfo> extras_;
    gfx::Image::Ptr mark_;
    RectF card_;
    RectF tiles_[5];
    int step_ = 0, prev_ = -1, dir_ = 1, hot_ = -1;
    double t0_ = 0, shown_at_ = 0, hold_ = -1;
    bool closing_ = false;
    UINT_PTR timer_ = 0;

    void frame() {
        timer_ = app_.after(16, [this] {
            timer_ = 0;
            if (closing_) return;
            if (IsWindowVisible(app_.hwnd()) && !IsIconic(app_.hwnd())) invalidate();
            frame();
        });
    }

    void sync_buttons() {
        back_->visible = step_ > 0;
        next_->update_look(std::string(step_ == last_ ? (guide_ ? "Done" : "Let's go") : step_ == 0 ? "Show me" : "Next"));
        app_.relayout();
    }

    void go(int s) {
        if (s > last_) {
            close();
            return;
        }
        s = std::clamp(s, 0, last_);
        if (s == step_) return;
        dir_ = s > step_ ? 1 : -1;
        prev_ = step_;
        step_ = s;
        shown_at_ = mono();
        hold_ = -1;
        hot_ = -1;
        sync_buttons();
    }

    void close() {
        if (closing_) return;
        closing_ = true;
        app_.cfg.set("tutorial_seen", true);
        app_.save_now();
        App* a = &app_;
        a->after(1, [a] { a->remove_cover(); });
    }

    int tile_at(float x, float y) const {
        if (guide_ || step_ != 5) return -1;
        for (int i = 0; i < 5; ++i)
            if (tiles_[i].contains(x, y)) return i;
        return -1;
    }

    void paint_step(Canvas& c, int s, double t, float alpha, float dx) {
        if (alpha <= 0.01f) return;
        c.push_layer(card_, 18, alpha);
        D2D1_MATRIX_3X2_F old;
        c.rt()->GetTransform(&old);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Translation(dx, 0) * old);

        RectF art{card_.x + 24, card_.y + 24, card_.w - 48, std::min(250.0f, card_.h * 0.46f)};
        c.fill_rrect(art, 14, T().card2);
        c.push_clip(art);
        c.blob(art.cx(), art.cy(), art.w * 0.45f, ink(0.035f));
        if (guide_) {
            paint_guide(c, art, (*guide_)[s], t);
            c.pop_clip();
            const GStep& g = (*guide_)[s];
            float ty = art.b() + 20;
            c.text(g.eyebrow, F().tiny, {card_.x + 28, ty, card_.w - 56, 16}, ink(0.45f));
            c.text(g.title, F().h2, {card_.x + 28, ty + 18, card_.w - 56, 34}, T().text, HAlign::Left, VAlign::Middle);
            c.text(g.body, F().body, {card_.x + 28, ty + 56, card_.w - 56, 70}, T().muted, HAlign::Left, VAlign::Top, true);
            c.rt()->SetTransform(old);
            c.pop_layer();
            return;
        }
        switch (s) {
        case 0: art_welcome(c, art, t); break;
        case 1: art_login(c, art, t); break;
        case 2: art_spotify(c, art, t); break;
        case 3: art_share(c, art, t); break;
        case 4: art_tips(c, art, t); break;
        case 5: art_extras(c, art, t); break;
        default: art_done(c, art, t); break;
        }
        c.pop_clip();

        static const char* eyebrow[] = {"WELCOME", "STEP 1 OF 3", "STEP 2 OF 3", "STEP 3 OF 3", "TIPS", "EXTRAS", "DONE"};
        static const char* title[] = {"Welcome to Yoizentra",          "Log in with Discord",
                                      "Play music on Spotify",      "Press Start sharing",
                                      "Make it yours",              "A few extras, for fun",
                                      "You're all set"};
        static const char* body[] = {
            "Yoizentra puts the song you're listening to in your Discord status, line by line, right on the beat. "
            "Three quick steps and you're live.",
            "Click Yoizentra at the top left and press Sign in next to Discord. You sign in on Discord's own page, "
            "so Yoizentra never sees your password.",
            "Open the Spotify desktop app and play anything. Yoizentra sees what's playing and finds the synced lyrics "
            "by itself. You can follow along on Now Playing.",
            "It's the button at the top right. Your status then follows the song. Changing it automatically is against "
            "Discord's Terms of Service and can get your account banned. The chance is small, but it's at your own risk.",
            "Status sets how many lines show and how they change. Desktop lyrics (Ctrl+L) float the current line over "
            "your screen. Close the window and Yoizentra keeps going in the tray.",
            "None of these are needed for lyrics. Click one to have a look.",
            "Play a song and press Start sharing. You can open this guide again any time with How to at the top."};
        float ty = art.b() + 20;
        c.text(eyebrow[s], F().tiny, {card_.x + 28, ty, card_.w - 56, 16}, ink(0.45f));
        c.text(title[s], F().h2, {card_.x + 28, ty + 18, card_.w - 56, 34}, T().text, HAlign::Left, VAlign::Middle);
        if (s != 5 || card_.h > 440)
            c.text(body[s], F().body, {card_.x + 28, ty + 56, card_.w - 56, 70}, T().muted, HAlign::Left, VAlign::Top, true);

        c.rt()->SetTransform(old);
        c.pop_layer();
    }

    void mark(Canvas& c, RectF r, float a) {
        if (mine_.shape) mine_.shape(c, r, ink(a));
        else if (mine_.img) c.image(*mine_.img, r, a);
        else if (mine_.glyph) c.text(mine_.glyph, with_size(F().icon, r.h * 0.45f), r, ink(a), HAlign::Center, VAlign::Middle);
    }

    void paint_guide(Canvas& c, RectF a, const GStep& g, double t) {
        switch (g.art) {
        case 0: guide_pages(c, a, g, t); break;
        case 1: guide_button(c, a, g, t); break;
        case 2: guide_toggles(c, a, g, t); break;
        default: guide_done(c, a, t); break;
        }
    }

    void guide_pages(Canvas& c, RectF a, const GStep& g, double t) {
        float e = eo(t / 0.5);
        float mx = a.x + a.w * 0.27f, my = a.cy();
        c.blob(mx, my, 80, ink(0.07f * e));
        c.stroke_ellipse(mx, my, 50, 50, ink(0.12f * e), 1.5f);
        c.arc(mx, my, 62, -90 + static_cast<float>(t) * 30, 90, ink(0.2f * e), 1.5f);
        float ms = 46 * (0.8f + 0.2f * e);
        mark(c, {mx - ms / 2, my - ms / 2, ms, ms}, e);
        int n = static_cast<int>(g.rows.size());
        float rh = 34, lx = a.x + a.w * 0.52f, lw = std::min(230.0f, a.r() - lx - 24);
        float top = a.cy() - n * rh / 2;
        int cur = static_cast<int>(t / 1.1) % std::max(1, n);
        for (int i = 0; i < n; ++i) {
            float ei = eo(seg(t, 0.08 * i, 0.08 * i + 0.4));
            RectF r{lx + 12 * (1 - ei), top + i * rh, lw, rh - 4};
            bool on = i == cur;
            if (on) c.fill_rrect(r, 9, ink(0.08f * ei));
            c.text(g.rows[i].first, F().icon, {r.x + 12, r.y, 20, r.h}, ink((on ? 0.95f : 0.55f) * ei), HAlign::Center, VAlign::Middle);
            c.text(g.rows[i].second, on ? F().bodyb : F().body, {r.x + 42, r.y, r.w - 50, r.h}, ink((on ? 0.95f : 0.6f) * ei),
                   HAlign::Left, VAlign::Middle, false, true);
        }
    }

    void guide_button(Canvas& c, RectF a, const GStep& g, double t) {
        double cyc = std::fmod(t, 4.6);
        float w = std::min(400.0f, a.w - 48);
        RectF card{a.cx() - w / 2, a.y + 40, w, 64};
        c.fill_rrect(card, 12, T().card);
        c.stroke_rrect(card, 12, T().line);
        std::string head = g.rows.empty() ? "" : g.rows[0].first, sub = g.rows.empty() ? "" : g.rows[0].second;
        c.fill_rrect({card.x + 14, card.cy() - 18, 36, 36}, 10, ink(0.08f));
        mark(c, {card.x + 22, card.cy() - 10, 20, 20}, 0.9f);
        float bw = std::max(84.0f, gfx::measure(g.button, F().bodyb).w + 32);
        RectF btn{card.r() - 14 - bw, card.cy() - 16, bw, 32};
        c.text(head, F().bodyb, {card.x + 62, card.y + 13, btn.x - card.x - 72, 20}, T().text, HAlign::Left, VAlign::Middle, false, true);
        c.text(sub, F().small, {card.x + 62, card.y + 33, btn.x - card.x - 72, 18}, T().muted, HAlign::Left, VAlign::Middle, false, true);
        float press = eo(seg(cyc, 1.1, 1.2)) * (1 - eo(seg(cyc, 1.25, 1.45)));
        RectF bb = btn.inset(press * 2, press * 1.5f, press * 2, press * 1.5f);
        c.fill_rrect(bb, 8, T().text);
        c.text(g.button, F().bodyb, bb, T().card, HAlign::Center, VAlign::Middle);
        float re = eo(seg(cyc, 1.35, 1.75)) * (1 - eo(seg(cyc, 4.2, 4.5)));
        if (re > 0.01f) {
            float rw = gfx::measure(g.result, F().bodyb).w + 58;
            RectF chip{a.cx() - rw / 2, card.b() + 22 + 8 * (1 - re), rw, 36};
            c.fill_rrect(chip, 18, T().card.with_alpha(re));
            c.stroke_rrect(chip, 18, T().line.with_alpha(re));
            Color gr = Color::hex("#23a55a").with_alpha(re);
            c.fill_ellipse(chip.x + 20, chip.cy(), 9, 9, gr);
            c.stroke_svg("M5 12.5 L10 17.5 L19.5 7", 24, 24, {chip.x + 13, chip.cy() - 7, 14, 14}, Color{1, 1, 1, re}, 3.2f);
            c.text(g.result, F().bodyb, {chip.x + 38, chip.y, chip.w - 46, chip.h}, ink(re), HAlign::Left, VAlign::Middle);
        }
        float p = eio(seg(cyc, 0.15, 1.1));
        float sx = a.r() - 50, sy = a.b() - 26;
        pointer(c, sx + (btn.cx() - sx) * p, sy + (btn.cy() + 4 - sy) * p, 1 - eo(seg(cyc, 3.9, 4.3)));
        ripple(c, btn.cx(), btn.cy(), seg(cyc, 1.15, 1.75));
    }

    void guide_toggles(Canvas& c, RectF a, const GStep& g, double t) {
        double cyc = std::fmod(t, 5.0);
        int n = static_cast<int>(g.rows.size());
        float rh = 52, w = std::min(420.0f, a.w - 48);
        RectF card{a.cx() - w / 2, a.cy() - n * rh / 2 - 6, w, n * rh + 12};
        c.fill_rrect(card, 12, T().card);
        c.stroke_rrect(card, 12, T().line);
        for (int i = 0; i < n; ++i) {
            float y = card.y + 6 + i * rh;
            if (i) c.fill_rect({card.x + 16, y, card.w - 32, 1}, T().line);
            c.text(g.rows[i].first, F().bodyb, {card.x + 18, y + 8, card.w - 100, 20}, T().text, HAlign::Left, VAlign::Middle, false, true);
            c.text(g.rows[i].second, F().small, {card.x + 18, y + 27, card.w - 100, 18}, T().muted, HAlign::Left, VAlign::Middle, false, true);
            float on = eo(seg(cyc, 0.6 + 0.6 * i, 0.85 + 0.6 * i)) * (1 - eo(seg(cyc, 4.5, 4.8)));
            RectF tg{card.r() - 18 - 44, y + rh / 2 - 11, 44, 22};
            c.fill_rrect(tg, 11, ink(0.12f + 0.73f * on));
            c.fill_ellipse(tg.x + 11 + 22 * on, tg.cy(), 8, 8, on > 0.5f ? T().card : ink(0.6f));
        }
    }

    void guide_done(Canvas& c, RectF a, double t) {
        float e = eo(t / 0.6);
        float cx = a.cx(), cy = a.cy() - 4;
        for (int i = 0; i < 14; ++i) {
            double p = std::fmod(t * 0.35 + i * 0.137, 1.0);
            float x = cx + std::sin(i * 2.3f) * (60 + i * 9.0f);
            float y = a.b() - static_cast<float>(p) * a.h;
            c.fill_ellipse(x, y, 1.6f, 1.6f, ink(0.35f * std::sin(static_cast<float>(p) * 3.14159f)));
        }
        c.blob(cx, cy, 90, ink(0.08f * e));
        float ms = 60 * (0.6f + 0.4f * eo(t / 0.5));
        mark(c, {cx - ms / 2, cy - ms / 2, ms, ms}, e);
        float ce = eo(seg(t, 0.35, 0.8));
        float bx = cx + 30, by = cy + 26;
        c.fill_ellipse(bx, by, 14 * ce, 14 * ce, Color::hex("#23a55a"));
        if (ce > 0.5f) c.stroke_svg("M5 12.5 L10 17.5 L19.5 7", 24, 24, {bx - 8, by - 8, 16, 16}, Color{1, 1, 1, 1}, 3.2f);
        c.arc(cx, cy, 56, -90 + static_cast<float>(t) * 40, 360 * eio(seg(t, 0.1, 1.0)), ink(0.25f), 1.5f);
    }

    void art_welcome(Canvas& c, RectF a, double t) {
        RectF p{a.cx() - 150, a.cy() - 82, 300, 164};
        float e = eo(t / 0.6);
        p.y += 10 * (1 - e);
        c.fill_rrect(p, 12, T().card.with_alpha(e));
        c.stroke_rrect(p, 12, T().line.with_alpha(e));
        c.vgradient_rect({p.x + 1, p.y + 1, p.w - 2, 46}, ink(0.16f * e), ink(0.05f * e));
        float ax = p.x + 46, ay = p.y + 50;
        c.fill_ellipse(ax, ay, 27, 27, T().card.with_alpha(e));
        c.fill_ellipse(ax, ay, 22, 22, ink(0.22f * e));
        if (mark_) c.image(*mark_, {ax - 12, ay - 12, 24, 24}, e);
        c.fill_ellipse(ax + 16, ay + 16, 6.5f, 6.5f, T().card.with_alpha(e));
        c.fill_ellipse(ax + 16, ay + 16, 4.5f, 4.5f, Color::hex("#23a55a").with_alpha(e));
        c.text("you", F().bodyb, {p.x + 20, p.y + 80, 200, 20}, ink(e));
        RectF bub{p.x + 16, p.y + 108, p.w - 32, 40};
        c.fill_rrect(bub, 9, T().card2.with_alpha(e));
        int i = static_cast<int>(t / 1.9) % 3;
        double f = std::fmod(t, 1.9);
        float la = eo(f / 0.35) * e;
        c.text(NOTE, F().bodyb, {bub.x + 12, bub.y, 18, bub.h}, ink(0.8f * la), HAlign::Left, VAlign::Middle);
        c.text(LINES[i], F().body, {bub.x + 32, bub.y + 6 * (1 - la), bub.w - 40, bub.h}, ink(la), HAlign::Left,
               VAlign::Middle, false, true);
    }

    void art_login(Canvas& c, RectF a, double t) {
        RectF side{a.x + a.w / 2 - 130, a.y + 16, 260, a.h - 32};
        c.fill_rrect(side, 10, T().card);
        c.stroke_rrect(side, 10, T().line);
        RectF chip{side.x + 12, side.y + 12, side.w - 24, 36};
        double cyc = std::fmod(t, 3.6);
        float open = eo(seg(cyc, 1.3, 1.6)) * (1 - eo(seg(cyc, 3.2, 3.5)));
        for (int i = 0; i < 4; ++i) {
            float y = chip.b() + 18 + i * 26;
            if (y + 14 > side.b()) break;
            c.fill_rrect({side.x + 16, y, 14, 14}, 4, ink(0.14f * (1 - open)));
            c.fill_rrect({side.x + 38, y + 3, 70.0f + (i * 37) % 50, 8}, 4, ink(0.1f * (1 - open)));
        }
        float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(t) * 3.2f);
        c.fill_rrect(chip, 10, ink(0.06f + 0.06f * open));
        paint_brackets(c, chip, bracket_color().with_alpha(0.45f + 0.5f * pulse), 4, 8);
        c.text("Yoizentra", with_size(F().brand, 13.5f), {chip.x + 14, chip.y, chip.w - 20, chip.h}, T().text, HAlign::Left,
               VAlign::Middle);
        if (open > 0.01f) {
            const char* rows[] = {"Discord", "Spotify", "TikTok"};
            for (int i = 0; i < 3; ++i) {
                RectF r{side.x + 12, chip.b() + 12 + i * 34.0f + 6 * (1 - open), side.w - 24, 28};
                if (r.b() > side.b() - 4) break;
                c.fill_rrect(r, 6, T().card2.with_alpha(open));
                c.text(rows[i], F().bodyb, r.inset(12, 0, 0, 0), ink(0.9f * open), HAlign::Left, VAlign::Middle);
                RectF b{r.r() - 62, r.y + 4, 56, 20};
                c.fill_rrect(b, 5, ink((i ? 0.12f : 0.9f) * open));
                c.text("Sign in", F().small, b, i ? ink(0.7f * open) : T().card.with_alpha(open), HAlign::Center, VAlign::Middle);
            }
        }
        float p = eio(seg(cyc, 0.1, 1.1));
        float px = a.r() - 40 + (chip.x + 120 - (a.r() - 40)) * p, py = a.b() - 40 + (chip.cy() - (a.b() - 40)) * p;
        ripple(c, chip.x + 120, chip.cy(), seg(cyc, 1.15, 1.75));
        pointer(c, px, py, 1 - eo(seg(cyc, 1.9, 2.2)));
    }

    void art_spotify(Canvas& c, RectF a, double t) {
        RectF cov{a.x + 34, a.cy() - 58, 116, 116};
        c.gradient_rrect(cov, 10, ink(0.35f), ink(0.08f));
        c.fill_ellipse(cov.cx(), cov.cy(), 20, 20, ink(0.12f));
        c.fill_ellipse(cov.cx(), cov.cy(), 5, 5, T().card2);
        float tx = cov.r() + 22;
        c.text("Your song", F().h2, {tx, cov.y + 2, 220, 28}, T().text);
        c.text("Any artist", F().small, {tx, cov.y + 30, 220, 18}, T().muted);
        float prog = static_cast<float>(std::fmod(t * 0.12, 1.0));
        RectF bar{tx, cov.y + 60, std::min(200.0f, a.r() - tx - 30), 4};
        c.fill_rrect(bar, 2, ink(0.12f));
        c.fill_rrect({bar.x, bar.y, bar.w * prog, 4}, 2, ink(0.8f));
        RectF chip{tx, cov.y + 80, 120, 26};
        c.fill_rrect(chip, 13, ink(0.08f));
        c.text("\xE2\x9C\x93  Lyrics found", F().small, chip, ink(0.85f), HAlign::Center, VAlign::Middle);
        float lx = a.r() - 210;
        if (lx > tx + 120) {
            int cur = static_cast<int>(t / 1.3) % 3;
            for (int i = 0; i < 3; ++i) {
                bool on = i == cur;
                c.text(LINES[i], on ? F().bodyb : F().small, {lx, a.cy() - 46 + i * 34, 190, 30},
                       ink(on ? 0.95f : 0.35f), HAlign::Left, VAlign::Middle, true);
            }
        }
    }

    void art_share(Canvas& c, RectF a, double t) {
        double cyc = std::fmod(t, 4.6);
        bool on = cyc > 1.3 && cyc < 4.2;
        RectF top{a.x + 24, a.y + 24, a.w - 48, 52};
        c.fill_rrect(top, 10, T().card);
        c.stroke_rrect(top, 10, T().line);
        Color live = Color::hex("#23a55a");
        c.fill_ellipse(top.r() - 200, top.cy(), 4.5f, 4.5f, on ? live : ink(0.35f));
        c.text(on ? "Sharing" : "Stopped", F().bodyb, {top.r() - 188, top.y + 8, 90, 18}, T().text);
        c.text(on ? "Live" : "Ready", F().small, {top.r() - 188, top.y + 26, 90, 16}, T().muted);
        RectF btn{top.r() - 116, top.y + 10, 104, 32};
        c.fill_rrect(btn, 8, on ? ink(0.12f) : T().text);
        c.text(on ? "Stop sharing" : "Start sharing", F().bodyb, btn, on ? T().text : T().card, HAlign::Center,
               VAlign::Middle);
        c.text("Now Playing", F().bodyb, {top.x + 16, top.y, 140, top.h}, ink(0.7f), HAlign::Left, VAlign::Middle);
        RectF st{a.x + 24, top.b() + 22, a.w - 48, 58};
        c.fill_rrect(st, 10, T().card.with_alpha(0.7f));
        c.fill_ellipse(st.x + 30, st.cy(), 16, 16, ink(0.16f));
        if (mark_) c.image(*mark_, {st.x + 21, st.cy() - 9, 18, 18}, 0.9f);
        c.text("you", F().bodyb, {st.x + 56, st.y + 10, 200, 18}, T().text);
        float sa = eo(seg(cyc, 1.4, 1.8)) * (1 - eo(seg(cyc, 4.1, 4.4)));
        int li = static_cast<int>(std::max(0.0, cyc - 1.4) / 0.9) % 3;
        c.text(std::string(NOTE) + "  " + LINES[li], F().small, {st.x + 56, st.y + 30, st.w - 70, 18},
               ink(0.85f * sa), HAlign::Left, VAlign::Middle, false, true);
        if (sa < 0.99f)
            c.text("No status", F().small, {st.x + 56, st.y + 30, 200, 18}, ink(0.35f * (1 - sa)), HAlign::Left,
                   VAlign::Middle);
        float p = eio(seg(cyc, 0.1, 1.1));
        float px = a.x + 60 + (btn.cx() - a.x - 60) * p, py = a.b() - 20 + (btn.cy() - a.b() + 20) * p;
        ripple(c, btn.cx(), btn.cy(), seg(cyc, 1.15, 1.7));
        ripple(c, btn.cx(), btn.cy(), seg(cyc, 4.1, 4.6));
        pointer(c, px, py, 1);
    }

    void art_tips(Canvas& c, RectF a, double t) {
        RectF box{a.x + 24, a.y + 18, a.w - 48, 126};
        c.fill_rrect(box, 10, T().card);
        c.stroke_rrect(box, 10, T().line);
        auto label = [&](float y, const char* s) {
            c.text(s, F().bodyb, {box.x + 16, y, 200, 40}, T().text, HAlign::Left, VAlign::Middle);
        };
        label(box.y + 2, "Lines in status");
        int pick = 1 + static_cast<int>(t / 1.5) % 2;
        for (int i = 0; i < 3; ++i) {
            RectF s{box.r() - 16 - (3 - i) * 40.0f, box.y + 9, 36, 26};
            c.fill_rrect(s, 7, i + 1 == pick ? ink(0.85f) : ink(0.07f));
            c.text(std::to_string(i + 1), F().bodyb, s, i + 1 == pick ? T().card : T().muted, HAlign::Center,
                   VAlign::Middle);
        }
        c.fill_rect({box.x + 16, box.y + 42, box.w - 32, 1}, T().line);
        label(box.y + 43, "Mode");
        const char* modes[] = {"Lines", "Blocks"};
        for (int i = 0; i < 2; ++i) {
            RectF s{box.r() - 16 - (2 - i) * 70.0f, box.y + 50, 66, 26};
            c.fill_rrect(s, 7, i == 1 ? ink(0.85f) : ink(0.07f));
            c.text(modes[i], F().small, s, i == 1 ? T().card : T().muted, HAlign::Center, VAlign::Middle);
        }
        c.fill_rect({box.x + 16, box.y + 83, box.w - 32, 1}, T().line);
        label(box.y + 84, "Desktop lyrics");
        float on = eo(seg(std::fmod(t, 4.0), 0.6, 0.9)) * (1 - eo(seg(std::fmod(t, 4.0), 3.5, 3.8)));
        RectF tg{box.r() - 60, box.y + 94, 44, 22};
        c.fill_rrect(tg, 11, ink(0.12f + 0.73f * on));
        c.fill_ellipse(tg.x + 11 + 22 * on, tg.cy(), 8, 8, on > 0.5f ? T().card : ink(0.6f));
        RectF kb{tg.x - 62, tg.y + 1, 50, 20};
        c.stroke_rrect(kb, 5, ink(0.25f));
        c.text("Ctrl+L", F().tiny, kb, ink(0.6f), HAlign::Center, VAlign::Middle);
        if (on > 0.01f) {
            RectF ov{a.cx() - 150, a.b() - 52 + 8 * (1 - on), 300, 34};
            c.fill_rrect(ov, 17, Color{0, 0, 0, 0.55f * on});
            c.text(LINES[static_cast<int>(t / 1.6) % 3], F().bodyb, ov, Color{1, 1, 1, on}, HAlign::Center,
                   VAlign::Middle, false, true);
        }
    }

    void art_extras(Canvas& c, RectF a, double t) {
        static const char* names[] = {"Discord", "Roblox", "Free Games", "TikTok", "Facebook"};
        static const char* lines[] = {"Your Wrapped, and save avatars and banners",
                                      "Your year on Roblox, as a story",
                                      "Claims free games on Steam and Epic",
                                      "Keeps streaks, saves stories and videos",
                                      "Saves photos from your Messenger chats"};
        float gap = 8, w = (a.w - 32 - 4 * gap) / 5, h = a.h - 32;
        for (int i = 0; i < 5; ++i) {
            float e = eo(seg(t, 0.06 * i, 0.06 * i + 0.45));
            float bob = 3 * std::sin(static_cast<float>(t) * 1.6f + i * 0.9f);
            RectF r{a.x + 16 + i * (w + gap), a.y + 16 + bob + 14 * (1 - e), w, h};
            tiles_[i] = r;
            bool hot = hot_ == i;
            c.fill_rrect(r, 12, hot ? T().card2.with_alpha(e) : T().card.with_alpha(e));
            c.stroke_rrect(r, 12, ink((hot ? 0.35f : 0.1f) * e), hot ? 1.5f : 1);
            float isz = 30;
            RectF ir{r.cx() - isz / 2, r.y + 22, isz, isz};
            const auto& info = extras_[i];
            if (info.shape) info.shape(c, ir, ink(e));
            else if (info.img) c.image(*info.img, ir, e);
            c.text(names[i], F().bodyb, {r.x + 6, ir.b() + 12, r.w - 16, 20}, ink(e), HAlign::Center, VAlign::Middle,
                   false, true);
            c.text(lines[i], F().small, {r.x + 10, ir.b() + 36, r.w - 20, r.b() - ir.b() - 44}, T().muted.with_alpha(e),
                   HAlign::Center, VAlign::Top, true);
            if (hot) c.text("Open \xE2\x86\x92", F().small, {r.x, r.b() - 28, r.w, 20}, ink(0.8f), HAlign::Center, VAlign::Middle);
        }
    }

    void art_done(Canvas& c, RectF a, double t) {
        float e = eo(t / 0.6);
        float cx = a.cx(), cy = a.cy() - 4;
        for (int i = 0; i < 14; ++i) {
            double p = std::fmod(t * 0.35 + i * 0.137, 1.0);
            float x = cx + std::sin(i * 2.3f) * (60 + i * 9.0f);
            float y = a.b() - static_cast<float>(p) * a.h;
            float al = 0.35f * std::sin(static_cast<float>(p) * 3.14159f);
            c.fill_ellipse(x, y, 1.6f, 1.6f, ink(al));
        }
        c.blob(cx, cy, 90, ink(0.08f * e));
        float s = 0.6f + 0.4f * eo(t / 0.5);
        float ms = 72 * s;
        if (mark_) c.image(*mark_, {cx - ms / 2, cy - ms / 2, ms, ms}, e);
        float ce = eo(seg(t, 0.35, 0.8));
        float bx = cx + 30, by = cy + 26;
        c.fill_ellipse(bx, by, 14 * ce, 14 * ce, Color::hex("#23a55a"));
        if (ce > 0.5f) {
            c.line(bx - 6, by, bx - 1.5f, by + 4.5f, Color{1, 1, 1, 1}, 2.4f);
            c.line(bx - 1.5f, by + 4.5f, bx + 6, by - 4, Color{1, 1, 1, 1}, 2.4f);
        }
        c.arc(cx, cy, 56, -90 + static_cast<float>(t) * 40, 360 * eio(seg(t, 0.1, 1.0)), ink(0.25f), 1.5f);
    }
};

void App::show_tutorial() {
    if (has_cover()) return;
    std::string cat = cfg.flag("tutorial_seen") ? v_cat.get() : std::string("songs");
    auto w = std::make_unique<Tutorial>(*this, cat);
    Tutorial* raw = w.get();
    set_cover(std::move(w));
    raw->start();
    raw->focus();
}

}
