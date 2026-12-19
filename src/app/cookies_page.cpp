#include <cmath>
#include <cstdlib>

#include "app/app.h"
#include "app/facebook_ui.h"
#include "app/games_ui.h"
#include "app/roblox_ui.h"
#include "app/tiktok_ui.h"
#include "core/text.h"
#include "core/timeutil.h"

namespace ly::app {

namespace {

double clamp01(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
double seg(double t, double a, double b) { return clamp01((t - a) / (b - a)); }
float eo(double x) { return static_cast<float>(ease_out(clamp01(x))); }
Color ink(float a) { return T().text.with_alpha(a); }

void pointer(Canvas& c, float x, float y) {
    const char* d = "M0 0 L0 16 L4.4 12.2 L7.3 18.8 L9.9 17.7 L7.1 11.2 L12.8 11.2 Z";
    Color dark = T().bg;
    dark.a = 1;
    c.fill_svg(d, 13, 19, {x - 1.2f, y - 1.2f, 16, 22.5f}, dark);
    c.fill_svg(d, 13, 19, {x, y, 13.6f, 19.9f}, Color{1, 1, 1, 1});
}

struct Guide {
    std::string site;
    std::string cookie;
    std::vector<std::string> steps;
};

void paint_guide(Canvas& c, RectF r, const Guide& g, double t) {
    double k = std::fmod(t, 8.0);
    c.fill_rrect(r, 10, T().card2);
    c.stroke_rrect(r.inset(0.5f, 0.5f, 0.5f, 0.5f), 10, T().line);
    c.fill_rrect({r.x + 1, r.y + 1, r.w - 2, 34}, 10, ink(0.04f));
    for (int i = 0; i < 3; ++i) c.fill_ellipse(r.x + 16 + i * 13.0f, r.y + 17, 4, 4, ink(0.2f));
    RectF url{r.x + 64, r.y + 7, std::min(300.0f, r.w - 180), 20};
    c.fill_rrect(url, 10, ink(0.07f));
    c.text("\xF0\x9F\x94\x92 " + g.site, F().small, url.inset(10, 0, 6, 0), ink(0.75f), HAlign::Left, VAlign::Middle);
    RectF page{r.x + 1, r.y + 35, r.w - 2, r.h - 36};
    float dev = eo(seg(k, 0.6, 1.2));
    float split = page.y + page.h * (1 - 0.66f * dev);
    for (int i = 0; i < 3; ++i) {
        float y = page.y + 14 + i * 22.0f;
        if (y + 12 < split) c.fill_rrect({page.x + 18, y, 90.0f + i * 60, 10}, 5, ink(0.08f));
    }
    if (k < 1.6) {
        float a = eo(seg(k, 0.1, 0.4)) * (1 - eo(seg(k, 1.2, 1.6)));
        RectF key{r.r() - 70, r.y + 50, 46, 30};
        c.fill_rrect(key, 7, ink(0.9f * a));
        c.text("F12", F().bodyb, key, T().card2.with_alpha(a), HAlign::Center, VAlign::Middle);
    }
    if (dev <= 0.01f) return;
    RectF dt{page.x, split, page.w, page.b() - split};
    c.push_clip(dt);
    c.fill_rect(dt, T().card);
    c.fill_rect({dt.x, dt.y, dt.w, 1}, T().line);
    bool net = g.cookie.empty();
    const char* tabs[] = {"Elements", "Console", "Network", "Application"};
    float tx = dt.x + 12;
    int want = net ? 2 : 3;
    float on_tab = eo(seg(k, 1.5, 1.9));
    float want_x = 0, want_w = 0;
    for (int i = 0; i < 4; ++i) {
        float w = gfx::measure(tabs[i], F().small).w + 16;
        bool sel = i == want && on_tab > 0.5f;
        if (i == want) {
            want_x = tx;
            want_w = w;
        }
        c.text(tabs[i], F().small, {tx, dt.y + 4, w, 22}, ink(sel ? 0.95f : 0.45f), HAlign::Center, VAlign::Middle);
        if (sel) c.fill_rect({tx + 4, dt.y + 25, w - 8, 2}, ink(0.85f));
        tx += w;
    }
    c.fill_rect({dt.x, dt.y + 28, dt.w, 1}, T().line);
    float body_y = dt.y + 29;
    float sel_row = eo(seg(k, 2.6, 3.0));
    float copy = eo(seg(k, 4.0, 4.3)) * (1 - eo(seg(k, 7.2, 7.6)));
    float px = 0, py = 0;
    if (on_tab > 0.5f) {
        if (!net) {
            float lw = std::min(170.0f, dt.w * 0.32f);
            c.fill_rect({dt.x + lw, body_y, 1, dt.b() - body_y}, T().line);
            c.text("\xE2\x96\xBE Cookies", F().small, {dt.x + 10, body_y + 6, lw - 12, 18}, ink(0.6f));
            RectF leaf{dt.x + 6, body_y + 26, lw - 12, 20};
            c.fill_rrect(leaf, 4, ink(0.10f * eo(seg(k, 2.0, 2.3))));
            c.text("https://" + g.site, F().small, leaf.inset(14, 0, 2, 0), ink(0.85f), HAlign::Left, VAlign::Middle,
                   false, true);
            if (k > 2.2) {
                float cx = dt.x + lw + 10, cw = dt.r() - cx - 10;
                c.text("Name", F().tiny, {cx, body_y + 6, 120, 14}, ink(0.45f));
                c.text("Value", F().tiny, {cx + cw * 0.42f, body_y + 6, 120, 14}, ink(0.45f));
                const char* fill[] = {"_ga", "", "lang", "_gid"};
                fill[1] = g.cookie.c_str();
                for (int i = 0; i < 4; ++i) {
                    float y = body_y + 24 + i * 20.0f;
                    if (y + 18 > dt.b()) break;
                    bool tgt = i == 1;
                    if (tgt) c.fill_rect({cx - 4, y, cw + 8, 19}, ink(0.13f * sel_row + 0.1f * copy));
                    c.text(fill[i], tgt ? F().bodyb : F().small, {cx, y, cw * 0.4f, 19}, ink(tgt ? 0.95f : 0.4f),
                           HAlign::Left, VAlign::Middle);
                    c.text(tgt ? "AQB7xK2...fQ9" : "1.2.43918...", F().small, {cx + cw * 0.42f, y, cw * 0.58f, 19},
                           ink(tgt ? 0.8f : 0.3f), HAlign::Left, VAlign::Middle);
                }
                px = cx + cw * 0.55f;
                py = body_y + 24 + 20 + 10;
            } else {
                px = leaf.x + 60;
                py = leaf.cy();
            }
        } else {
            float lw = std::min(180.0f, dt.w * 0.34f);
            c.fill_rect({dt.x + lw, body_y, 1, dt.b() - body_y}, T().line);
            RectF filt{dt.x + 8, body_y + 5, lw - 16, 18};
            c.stroke_rrect(filt, 4, ink(0.18f));
            c.text("api", F().small, filt.inset(6, 0, 2, 0), ink(0.8f * eo(seg(k, 2.0, 2.2))), HAlign::Left, VAlign::Middle);
            const char* reqs[] = {"messages?limit=50", "science", "typing"};
            for (int i = 0; i < 3; ++i) {
                float y = body_y + 28 + i * 20.0f;
                if (y + 18 > dt.b()) break;
                if (i == 0) c.fill_rect({dt.x + 2, y, lw - 4, 19}, ink(0.12f * sel_row));
                c.text(reqs[i], F().small, {dt.x + 10, y, lw - 14, 19}, ink(i == 0 ? 0.85f : 0.4f), HAlign::Left,
                       VAlign::Middle, false, true);
            }
            if (sel_row > 0.5f) {
                float hx = dt.x + lw + 12, hw = dt.r() - hx - 10;
                c.text("Request Headers", F().tiny, {hx, body_y + 6, hw, 14}, ink(0.45f));
                const char* hn[] = {"accept", "authorization", "content-type"};
                const char* hv[] = {"*/*", "MTA5OTAx...Gx2", "application/json"};
                for (int i = 0; i < 3; ++i) {
                    float y = body_y + 24 + i * 20.0f;
                    if (y + 18 > dt.b()) break;
                    bool tgt = i == 1;
                    if (tgt) c.fill_rect({hx - 4, y, hw + 8, 19}, ink(0.13f * eo(seg(k, 3.2, 3.5)) + 0.1f * copy));
                    c.text(std::string(hn[i]) + ":", tgt ? F().bodyb : F().small, {hx, y, hw * 0.42f, 19},
                           ink(tgt ? 0.95f : 0.4f), HAlign::Left, VAlign::Middle);
                    c.text(hv[i], F().small, {hx + hw * 0.44f, y, hw * 0.56f, 19}, ink(tgt ? 0.8f : 0.3f), HAlign::Left,
                           VAlign::Middle);
                }
                px = hx + hw * 0.6f;
                py = body_y + 24 + 20 + 10;
            } else {
                px = dt.x + 60;
                py = body_y + 38;
            }
        }
    } else {
        px = want_x + want_w / 2;
        py = dt.y + 15;
    }
    if (copy > 0.01f) {
        RectF tip{px - 34, py - 34, 68, 22};
        c.fill_rrect(tip, 6, ink(0.9f * copy));
        c.text("Copied", F().small, tip, T().card.with_alpha(copy), HAlign::Center, VAlign::Middle);
    }
    c.pop_clip();
    if (k > 1.2 && k < 7.4) pointer(c, px, py);
}

}

void paint_discord_mark(Canvas& c, RectF r, Color col);

void App::guide_tick(Widget* how, Widget* art, std::shared_ptr<int> gen, int mine) {
    if (!how->visible || *gen != mine) return;
    if (page_ == "cookies" && IsWindowVisible(hwnd_)) art->invalidate();
    after(33, [this, how, art, gen, mine] { guide_tick(how, art, gen, mine); });
}

void App::page_cookies(Box* p) {
    header(p, "cookies", "Cookies", "Paste a cookie instead of signing in. Each one has a How to.");
    Card* warn = p->add<Card>(16);
    warn->margin.b = 14;
    Box* wr = ui::row(warn, 12);
    wr->cross = Align::Center;
    label(wr, glyph::SHIELD, F().icon, Ink(&Theme::muted));
    label(wr, "A cookie works like a password: whoever has it is signed in as you. Paste yours only here, and never send it to anyone. They stay on this PC.",
          F().small, Ink(&Theme::muted), true)
        ->flex = 1;

    struct Item {
        std::string name, what;
        std::function<void(Canvas&, RectF, Color)> mark;
        StrVar* var;
        std::function<bool()> on;
        std::function<void(const std::string&)> use;
        Guide guide;
        StrVar* first = nullptr;
        std::string first_name;
    };
    auto paint_sp = [](Canvas& c, RectF r, Color col) {
        c.fill_ellipse(r.cx(), r.cy(), r.w / 2, r.h / 2, col);
        Color bg = T().card2;
        for (int i = 0; i < 3; ++i) {
            float y = r.y + r.h * (0.34f + i * 0.17f), w = r.w * (0.62f - i * 0.1f);
            c.line(r.cx() - w / 2, y, r.cx() + w / 2, y + (i == 0 ? -1.5f : 0), bg, r.h * (0.09f - i * 0.012f));
        }
    };
    std::vector<Item> items = {
        {"Spotify", "sp_dc", paint_sp, &v_sp, [this] { return !trim(v_sp.get()).empty(); }, nullptr,
         {"open.spotify.com", "sp_dc",
          {"Open open.spotify.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://open.spotify.com.",
           "Find sp_dc, double-click its Value, copy it and paste it here."}}},
        {"Discord", "token", [](Canvas& c, RectF r, Color col) { paint_discord_mark(c, r, col); }, &v_dc,
         [this] { return !trim(v_dc.get()).empty(); }, nullptr,
         {"discord.com/app", "",
          {"Easier: Log in with Discord (click Yoizentra, top left) does this for you.",
           "Or: open discord.com/app in Chrome or Edge, press F12 and open Network. Type api in the filter.",
           "Click any channel, pick a request, and under Request Headers copy the value of authorization."}}},
        {"Roblox", ".ROBLOSECURITY", [](Canvas& c, RectF r, Color col) { RobloxUi::paint_mark(c, r, col); }, &v_rb,
         [this] { return !trim(v_rb.get()).empty(); }, nullptr,
         {"www.roblox.com", ".ROBLOSECURITY",
          {"Open roblox.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://www.roblox.com.",
           "Copy the whole Value of .ROBLOSECURITY (it starts with _|WARNING) and paste it here."}}},
        {"Steam", "steamLoginSecure", [](Canvas& c, RectF r, Color col) { GamesUi::paint_steam(c, r, col); },
         &v_ck_steam, [this] { return !gm->account_name(true).empty(); },
         [this](const std::string& v) { gm->import_cookie(true, v, [this](bool ok) { if (!ok) toast("Steam didn't take that cookie. Copy a fresh one.", glyph::WARN, 5000); }); },
         {"store.steampowered.com", "steamLoginSecure",
          {"Open store.steampowered.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://store.steampowered.com.",
           "Copy the Value of steamLoginSecure, paste it here and press Use."}}},
        {"Epic Games", "EPIC_EG1", [](Canvas& c, RectF r, Color col) { GamesUi::paint_epic(c, r, col); },
         &v_ck_epic, [this] { return !gm->account_name(false).empty(); },
         [this](const std::string& v) { gm->import_cookie(false, v, [this](bool ok) { if (!ok) toast("Epic didn't take that cookie. Copy a fresh one.", glyph::WARN, 5000); }); },
         {"store.epicgames.com", "EPIC_EG1",
          {"Open store.epicgames.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://store.epicgames.com.",
           "Copy the Value of EPIC_EG1, paste it here and press Use."}}},
        {"TikTok", "sessionid", [](Canvas& c, RectF r, Color col) { TikTokUi::paint_mark(c, r, col); }, &v_ck_tt,
         [this] { return !tt->account_name().empty(); }, [this](const std::string& v) { tt->import_cookie(v, [this](bool ok) { if (!ok) toast("TikTok didn't take that cookie. Copy a fresh one.", glyph::WARN, 5000); }); },
         {"www.tiktok.com", "sessionid",
          {"Open tiktok.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://www.tiktok.com.",
           "Copy the Value of sessionid, paste it here and press Use."}}},
        {"Facebook", "c_user and xs", [](Canvas& c, RectF r, Color col) { FacebookUi::paint_mark(c, r, col); }, &v_ck_fb,
         [this] { return !fb->account_name().empty(); }, [this](const std::string& v) { fb->import_cookie(v, [this](bool ok) { if (!ok) toast("Facebook didn't take those cookies. Copy fresh ones.", glyph::WARN, 5000); }); },
         {"www.facebook.com", "xs",
          {"Open facebook.com in Chrome or Edge and log in.",
           "Press F12, open Application, then Cookies \xE2\x86\x92 https://www.facebook.com.",
           "Copy the Value of c_user (only digits) and the Value of xs, paste both here and press Use."}},
         &v_ck_fbu, "c_user"},
    };

    Card* c = p->add<Card>();
    for (size_t i = 0; i < items.size(); ++i) {
        const Item& it = items[i];
        if (i) c->add<Separator>()->margin = Pad(0, 16, 0, 16);
        Box* top = ui::row(c, 12);
        top->cross = Align::Center;
        auto mark = it.mark;
        top->add<Painter>(34, 34, [mark](Canvas& cv, RectF rr) {
            cv.fill_rrect(rr, 9, T().card2);
            cv.stroke_rrect(rr.inset(0.5f), 8.5f, T().line);
            mark(cv, rr.inset(9, 9, 9, 9), T().text);
        });
        Box* tt2 = col(top);
        tt2->flex = 1;
        Box* nm = ui::row(tt2, 8);
        nm->cross = Align::Center;
        label(nm, it.name, F().bodyb);
        bool on = it.on();
        label(nm, on ? "Signed in" : "Not set", F().small, on ? Ink(GREEN) : Ink(&Theme::faint));
        label(tt2, it.what, F().small, Ink(&Theme::muted));
        Box* how = nullptr;
        auto* hb = top->add<Button>("How to", nullptr, Button::Ghost, "\xEE\xA2\x97", 30, -1, std::nullopt, 8);
        Box* fr = ui::row(c, 8);
        fr->margin.t = 10;
        if (it.first) {
            auto* f0 = fr->add<Field>(it.first, false);
            f0->fixed_w = 170;
            f0->placeholder = "Paste " + it.first_name;
        }
        auto* f = fr->add<Field>(it.var, true);
        f->fixed_w = -1;
        f->flex = 1;
        f->placeholder = "Paste " + (it.first ? it.guide.cookie : it.what);
        if (it.use) {
            StrVar* var = it.var;
            StrVar* first = it.first;
            auto use = it.use;
            fr->add<Button>("Use", [this, var, first, use] {
                std::string v = trim(var->get());
                if (v.empty() || (first && trim(first->get()).empty())) {
                    toast(first ? "Paste both cookies first." : "Paste the cookie first.", glyph::WARN);
                    return;
                }
                toast("Checking\xE2\x80\xA6", glyph::INFO, 1500);
                if (first) v = trim(first->get()) + "|" + v;
                post([this, var, first, use, v] {
                    use(v);
                    if (first) first->set("");
                    var->set("");
                });
            }, Button::Primary, nullptr, 36);
        }
        how = c->add<Box>(Box::Col, 6);
        how->margin.t = 12;
        how->visible = false;
        Guide g = it.guide;
        auto since = std::make_shared<double>(0);
        auto gen = std::make_shared<int>(0);
        auto* art = how->add<Painter>(-1, 210, [g, since](Canvas& cv, RectF rr) {
            static const char* ft = std::getenv("YOIZENTRA_COOKIE_T");
            paint_guide(cv, rr, g, ft ? std::atof(ft) : mono() - *since);
        });
        art->cur = Cursor::Arrow;
        for (size_t s = 0; s < g.steps.size(); ++s) {
            Box* sr = ui::row(how, 10);
            sr->cross = Align::Start;
            sr->margin.t = s ? 2 : 6;
            label(sr, std::to_string(s + 1), F().bodyb, Ink(&Theme::muted))->fixed_w = 14;
            label(sr, g.steps[s], F().small, Ink(&Theme::text), true)->flex = 1;
        }
        if (const char* dev = std::getenv("YOIZENTRA_COOKIE_HOW"); dev && std::atoi(dev) == static_cast<int>(i)) {
            how->visible = true;
            hb->update_look(std::string("Hide"));
            *since = mono();
        }
        hb->command = [this, how, art, since, gen, hb] {
            post([this, how, art, since, gen, hb] {
                how->visible = !how->visible;
                hb->update_look(std::string(how->visible ? "Hide" : "How to"));
                *since = mono();
                ++*gen;
                relayout();
                if (how->visible) guide_tick(how, art, gen, *gen);
            });
        };
    }
}

}
