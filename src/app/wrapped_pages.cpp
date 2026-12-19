#include <map>
#include <random>

#include "app/games_ui.h"
#include "app/wrapped_parts.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "wrapped/textscan.h"

namespace ly::app {

using namespace wrapped;

namespace {

const Color WHITE = Color::hex("#ffffff");

const char* G(char32_t cp) {
    static std::map<char32_t, std::string> cache;
    auto& s = cache[cp];
    if (s.empty()) append_utf8(s, cp);
    return s.c_str();
}

std::string n(int64_t v) { return fmt_num(v); }
int64_t I(const Json& j) { return j.as_int(); }
double D(const Json& j) { return j.as_num(); }
std::string pct(int64_t a, int64_t b) { return std::to_string(a * 100 / std::max<int64_t>(1, b)); }

int argmax(const Json& a, int count) {
    int best = 0;
    for (int i = 1; i < count; ++i)
        if (a[size_t(i)].as_num() > a[size_t(best)].as_num()) best = i;
    return best;
}
double sum_of(const Json& a) {
    double s = 0;
    for (auto& x : a.arr()) s += x.as_num();
    return s;
}

std::string two(int v) {
    char b[8];
    std::snprintf(b, sizeof b, "%02d", v);
    return b;
}

}

Pill::Pill(std::string t, std::function<void()> c, bool l, float pt)
    : text(std::move(t)), cmd(std::move(c)), light(l), font(with_size(F().btn, pt)) {}

SizeF Pill::measure_self(float) { return {gfx::measure(text, font).w + 44, 42}; }

void Pill::paint(Canvas& c) {
    if (glass) {
        paint_glass(c, rect, rect.h / 2, Glass::Raised, hovered() ? 1.0f : 0.0f);
        c.text(text, font, rect, T().text, HAlign::Center, VAlign::Middle);
        return;
    }
    Color bg = light ? WHITE : Color::hex("#111111");
    if (hovered()) bg = light ? Color::hex("#e8e8e8") : Color::hex("#2a2a2a");
    c.fill_rrect(rect, rect.h / 2, bg);
    c.text(text, font, rect, light ? Color::hex("#000000") : WHITE, HAlign::Center, VAlign::Middle);
}

void paint_story_bg(Canvas& c, RectF r, const StoryTheme& th, float radius, unsigned seed, bool banner) {
    Color dark = Color::hex(th.dark), main = Color::hex(th.main), glow = Color::hex(th.glow);
    c.push_layer(r, radius);
    c.gradient_rrect(r, 0, dark, main, true);
    float big = std::max(r.w, r.h);
    if (banner) {
        c.blob(r.x + r.w * 0.88f, r.y + r.h * 0.15f, 0.35f * big * 0.9f, glow.with_alpha(0.85f));
        c.blob(r.x + r.w * 0.1f, r.y + r.h * 1.0f, 0.28f * big * 0.9f, mix(main, WHITE, 0.2f).with_alpha(0.8f));
    } else {
        std::mt19937 rng(seed);
        auto uni = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
        float x1 = uni(0.6f, 1.0f), y1 = uni(0.0f, 0.4f), r1 = uni(0.28f, 0.4f);
        float x2 = uni(0.0f, 0.35f), y2 = uni(0.6f, 1.0f), r2 = uni(0.22f, 0.32f);
        c.blob(r.x + r.w * x1, r.y + r.h * y1, r1 * big * 1.1f, glow.with_alpha(0.8f));
        c.blob(r.x + r.w * x2, r.y + r.h * y2, r2 * big * 1.1f, mix(main, WHITE, 0.2f).with_alpha(0.75f));
    }
    c.pop_layer();
}

Banner::Banner(float h, const StoryTheme& t, std::function<void(Canvas&, RectF)> dr) : th(t), draw(std::move(dr)) {
    fixed_h = h;
    align = Align::Fill;
}

void Banner::layout(RectF r) {
    rect = r;
    if (pill) {
        SizeF s = pill->measure(r.w);
        pill->layout({r.r() - 28 - s.w, r.b() - 40 - s.h / 2, s.w, s.h});
    }
}

void Banner::paint(Canvas& c) {
    paint_glass(c, rect, 14, Glass::Content);
    paint_light(c, 14);
    if (pill) pill->glass = true;
    if (draw) draw(c, rect);
    paint_kids(c);
}

void paint_avatar(Canvas& c, RectF r, const gfx::Image::Ptr& img, const std::string& label, const std::string& seed,
                  float radius_k) {
    float rad = r.w * radius_k;
    if (img) {
        c.image(*img, r, 1.0f, rad);
        return;
    }
    const std::string& s = seed.empty() ? (label.empty() ? std::string("?") : label) : seed;
    unsigned sum = 0;
    for (auto ch : to_u32(s)) sum += static_cast<unsigned>(ch);
    Color col = VIVID[sum % VIVID.size()];
    c.gradient_rrect(r, rad, mix(col, WHITE, 0.2f), mix(col, Color::hex("#000000"), 0.3f), true);
    std::string letters;
    int words = 0;
    std::u32string u = to_u32(label);
    for (size_t i = 0; i < u.size() && words < 2; ++i) {
        if (is_word(u[i]) && (i == 0 || !is_word(u[i - 1]))) {
            append_utf8(letters, u[i]);
            ++words;
        }
    }
    letters = upper(letters);
    if (letters.empty()) letters = "?";
    gfx::Font f = F().bodyb;
    f.size = r.w * (words < 2 ? 0.42f : 0.34f);
    c.text(letters, f, r, WHITE, HAlign::Center, VAlign::Middle);
}

Avatar::Avatar(float size, gfx::Image::Ptr i, std::string l, std::string s, float rk)
    : img(std::move(i)), label(std::move(l)), seed(std::move(s)), radius_k(rk) {
    fixed_w = fixed_h = size;
}

void Avatar::paint(Canvas& c) { paint_avatar(c, rect, img, label, seed, radius_k); }

bool emoji_drawable(const std::string& key) {
    if (match_custom_emoji(key)) return false;
    std::u32string s = to_u32(key);
    if (s.empty()) return false;
    if (s[0] >= 0x1F1E6 && s[0] <= 0x1F1FF) return false;
    if (s.find(0x20E3) != std::u32string::npos) return false;
    return true;
}

void paint_emoji(Canvas& c, RectF r, const std::string& key, const gfx::Image::Ptr& img, Color text) {
    if (img) {
        c.image(*img, r);
        return;
    }
    if (emoji_drawable(key)) {
        gfx::Font f{L"Segoe UI Emoji", r.h * 0.78f, 400};
        c.text(emoji_show(key), f, r.inset(-r.w * 0.3f, -r.h * 0.2f, -r.w * 0.3f, -r.h * 0.2f), text, HAlign::Center, VAlign::Middle);
        return;
    }
    gfx::Font f = F().bodyb;
    c.text(emoji_label(key), f, r.inset(-200, 0, -200, 0), text, HAlign::Center, VAlign::Middle);
}

EmojiPic::EmojiPic(float size, std::string k, gfx::Image::Ptr i) : key(std::move(k)), img(std::move(i)) {
    fixed_h = size;
    fixed_w = size;
}

SizeF EmojiPic::measure_self(float) {
    if (img || emoji_drawable(key)) return {fixed_w, fixed_h};
    return {std::max(fixed_w, gfx::measure(emoji_label(key), F().bodyb).w), fixed_h};
}

void EmojiPic::paint(Canvas& c) {
    if (!img && !emoji_drawable(key)) {
        c.text(emoji_label(key), F().bodyb, rect, T().text, HAlign::Center, VAlign::Middle);
        return;
    }
    paint_emoji(c, rect, key, img, T().text);
}

void paint_bar(Canvas& c, RectF r, const std::vector<std::pair<float, Color>>& parts) {
    float h = std::min(r.h, 6.0f);
    RectF t{r.x, r.cy() - h / 2, r.w, h};
    c.fill_rrect(t, h / 2, T().off);
    float x = t.x;
    for (size_t i = 0; i < parts.size(); ++i) {
        float frac = parts[i].first;
        if (frac <= 0) continue;
        float w = t.w * std::min(1.0f, frac);
        if (x + w > t.r()) w = t.r() - x;
        c.fill_rrect({x, t.y, std::max(h, w), h}, h / 2, shade(static_cast<int>(i)));
        x += w;
    }
}

Painter* bar_widget(Widget* parent, std::vector<std::pair<float, Color>> parts, float h) {
    auto* p = parent->add<Painter>(-1, h, [parts](Canvas& c, RectF r) { paint_bar(c, r, parts); });
    p->align = Align::Fill;
    return p;
}

void WrappedUi::tiles(Box* parent, const std::vector<std::tuple<std::string, std::string, const char*, Color>>& items,
                      int cols) {
    Box* grid = col(parent, 14);
    grid->margin.t = 14;
    Box* r = nullptr;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i % cols == 0) {
            r = ui::row(grid, 14);
            r->cross = Align::Fill;
        }
        auto& [value, label, glyph, color] = items[i];
        Card* c = r->add<Card>(16);
        c->flex = 1;
        (void)color;
        const char* g = glyph;
        Box* top = ui::row(c, 8);
        top->cross = Align::Center;
        top->add<Painter>(16, 16, [g](Canvas& cc, RectF rr) {
            if (std::string_view(g) == "@steam") return GamesUi::paint_steam(cc, rr.inset(1.5f, 1.5f, 1.5f, 1.5f), T().faint);
            if (std::string_view(g) == "@epic") return GamesUi::paint_epic(cc, rr.inset(1.5f, 1, 1.5f, 1), T().faint);
            cc.text(g, gfx::Font{gfx::icon_family(), 13, 400}, rr, T().faint, HAlign::Center, VAlign::Middle);
        });
        auto* lb = app.label(top, label, F().small, Ink(&Theme::muted), true);
        lb->flex = 1;
        auto* v = app.label(c, value, with_size(F().hero, value.size() > 8 ? 19.0f : 24.0f), Ink(&Theme::text), true);
        v->margin.t = 14;
    }
    if (r && items.size() % cols) {
        for (size_t k = items.size() % cols; k < static_cast<size_t>(cols); ++k) r->add<Spacer>(0, 0)->flex = 1;
    }
}

void WrappedUi::rank_row(Box* parent, int i, const std::string& title, const std::string& sub,
                         const std::string& value, std::vector<std::pair<float, Color>> parts,
                         std::function<Widget*(Widget*)> pic, bool sep,
                         std::pair<std::string, std::function<void()>> action) {
    if (sep) parent->add<Separator>()->margin = Pad(0, 10, 0, 10);
    Box* r = ui::row(parent, 0);
    auto* num = app.label(r, std::to_string(i), F().bodyb,
                          i <= 3 ? Ink(&Theme::text) : Ink(&Theme::faint));
    num->fixed_w = 30;
    if (pic) pic(r)->margin.r = 12;
    Box* mid = col(r);
    mid->flex = 1;
    Box* top = ui::row(mid, 0);
    auto* t = app.label(top, title, F().bodyb);
    t->flex = 0;
    if (!sub.empty()) {
        auto* s = app.label(top, sub, F().small, Ink(&Theme::muted));
        s->margin.l = 8;
        s->flex = 1;
    } else {
        top->add<Spacer>(0, 0)->flex = 1;
    }
    auto* v = app.label(top, value, F().bodyb);
    v->margin.l = 8;
    if (!action.first.empty()) {
        auto* b = top->add<Button>(action.first, action.second, Button::Ghost, nullptr, 22, -1, F().small, 7);
        b->margin.l = 8;
    }
    bar_widget(mid, std::move(parts))->margin.t = 6;
}

void WrappedUi::lines(Box* card, const std::vector<std::tuple<const char*, Color, std::string>>& rows) {
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& [glyph, col, line] = rows[i];
        Box* r = ui::row(card, 12);
        r->cross = Align::Start;
        if (i) r->margin.t = 12;
        const char* g = glyph;
        Color cc = col;
        r->add<Painter>(30, 30, [g, cc](Canvas& c, RectF rr) { paint_tile(c, rr, g, cc); });
        auto* l = app.label(r, line, F().body, Ink(&Theme::text), true);
        l->flex = 1;
        l->margin.t = 5;
    }
}

void WrappedUi::chart(Box* parent, std::vector<double> vals, std::vector<std::string> labels, int every,
                      float height) {
    auto* p = parent->add<Painter>(-1, height, [vals, labels, every](Canvas& c, RectF r) {
        double top = 0;
        for (double v : vals) top = std::max(top, v);
        if (top <= 0) top = 1;
        size_t n = vals.size();
        float bw = r.w / std::max<size_t>(1, n);
        for (size_t i = 0; i < n; ++i) {
            float bh = static_cast<float>((r.h - 22) * vals[i] / top);
            float x0 = r.x + i * bw + bw * 0.16f;
            c.fill_rrect({x0, r.b() - 18 - bh, bw * 0.68f, bh}, std::min(3.0f, bw * 0.2f), vals[i] == top ? shade(0) : shade(2));
            if (i % every == 0 && i < labels.size())
                c.text(labels[i], F().small, {x0 + bw * 0.34f - 30, r.b() - 14, 60, 16}, T().faint, HAlign::Center,
                       VAlign::Middle);
        }
    });
    p->align = Align::Fill;
    p->margin = Pad(0, 6, 0, 14);
}

void WrappedUi::emoji_grid(Box* parent, const Json& items, int per_row, float big, float small) {
    Box* grid = col(parent, 8);
    grid->margin.t = 6;
    grid->align = Align::Start;
    Box* r = nullptr;
    int j = 0;
    for (auto& it : items.arr()) {
        if (j % per_row == 0) {
            r = ui::row(grid, 8);
            r->cross = Align::Fill;
        }
        std::string e = it[size_t(0)].str();
        Box* cell = r->add<Box>(Box::Col, 4);
        cell->bg = Ink(&Theme::card2);
        cell->radius = 8;
        cell->pad = Pad(12, 8);
        cell->cross = Align::Center;
        float sz = j == 0 ? big : small;
        cell->add<EmojiPic>(sz, e, emoji_img(e));
        app.label(cell, "\xC3\x97" + n(I(it[size_t(1)])), F().bodyb, Ink(&Theme::muted));
        ++j;
    }
}

void WrappedUi::pic_grid(Box* parent, const std::vector<PicTile>& items, int per_row, float side) {
    Box* grid = col(parent, 10);
    grid->margin.t = 4;
    grid->align = Align::Start;
    Box* r = nullptr;
    for (size_t k = 0; k < items.size(); ++k) {
        if (k % per_row == 0) r = ui::row(grid, 10);
        Color col = shade(k == 0 ? 0 : 1);
        PicTile it = items[k];
        bool named = !it.name.empty();
        r->add<Painter>(side, side + (named ? 40.0f : 22.0f), [it, side, col, named, first = k == 0](Canvas& c, RectF rr) {
            RectF pic{rr.x, rr.y, side, side};
            c.fill_rrect(pic, 10, T().card2);
            if (it.img) {
                c.image(*it.img, pic, 1.0f, 10);
            } else {
                c.push_clip(pic);
                c.text(it.name.empty() ? std::string("GIF") : it.name, F().small, {pic.x + 8, pic.y, pic.w - 16, pic.h},
                       T().muted, HAlign::Center, VAlign::Middle, true, true);
                c.pop_clip();
            }
            if (first) c.stroke_rrect(pic, 10, col, 2);
            float y = pic.b() + 4;
            if (named) {
                c.push_clip({rr.x, y, rr.w, 18});
                c.text(it.name, F().small, {rr.x, y, rr.w, 18}, T().text, HAlign::Center, VAlign::Middle, false, true);
                c.pop_clip();
                y += 18;
            }
            c.text("\xC3\x97" + it.count, F().bodyb, {rr.x, y, rr.w, 18}, col, HAlign::Center, VAlign::Middle);
        })->cur = Cursor::Arrow;
    }
}

void WrappedUi::chips(Box* parent, const std::vector<std::pair<std::string, std::string>>& items, int per_row) {
    Box* rows = col(parent, 8);
    rows->align = Align::Start;
    Box* r = nullptr;
    for (size_t k = 0; k < items.size(); ++k) {
        if (k % per_row == 0) r = ui::row(rows, 8);
        Box* chip = r->add<Box>(Box::Row, 6);
        chip->bg = Ink(&Theme::card2);
        chip->radius = 8;
        chip->pad = Pad(12, 6);
        app.label(chip, items[k].first, F().bodyb);
        app.label(chip, items[k].second, F().small, Ink(&Theme::muted));
    }
}

static void month_bars(const std::vector<std::pair<std::string, double>>& months, std::vector<double>& vals,
                       std::vector<std::string>& labels) {
    if (months.size() <= 24) {
        for (auto& [k, v] : months) {
            vals.push_back(v);
            labels.push_back(month_abbr(k));
        }
        return;
    }
    std::map<std::string, double> years;
    for (auto& [k, v] : months) years[k.substr(0, 4)] += v;
    for (auto& [y, v] : years) {
        vals.push_back(v);
        labels.push_back(y);
    }
}

void WrappedUi::fill_overview(Box* box, const Json& w) {
    const Json& u = w["user"];
    double per_day = D(w["total"]) / std::max<int64_t>(1, w["days"].as_int(365));
    std::string uid = u["id"].str();
    gfx::Image::Ptr av = user_img(uid, u);
    std::string uname = u["name"].str();
    std::string top_line = upper(uname.empty() ? std::string("YOU") : uname) + "  \xC2\xB7  " +
                           fmt_date(D(w["since"])) + " to " + fmt_date(D(w["when"]));
    std::string big = n(I(w["total"]));
    std::string sub = "messages sent  \xC2\xB7  about " + fmt_f(per_day, 1) + " a day";
    auto* b = box->add<Banner>(190, STORY_THEMES[0], [=](Canvas& c, RectF r) {
        RectF a{r.x + 30, r.cy() - 46, 92, 92};
        paint_avatar(c, a, av, uname, uid, 0.5f);
        float x = r.x + 30 + 92 + 24;
        c.text(top_line, F().tiny, {x, r.y + 40, r.w - x - 30, 16}, T().faint);
        c.text(big, F().hero, {x, r.y + 52, r.w, 70}, T().text, HAlign::Left, VAlign::Middle);
        c.text(sub, F().body, {x, r.y + 124, r.w - x, 20}, T().muted);
    });
    b->pill = b->add<Pill>("\xE2\x96\xB6  Replay story", [this] { story(); });

    int64_t tot = std::max<int64_t>(1, I(w["total"]));
    Card* sp = box->add<Card>();
    sp->margin.t = 14;
    app.eyebrow(sp, "Where your messages went");
    bar_widget(sp, {{static_cast<float>(D(w["server_total"]) / tot), hexc("#22c55e")},
                    {static_cast<float>(D(w["dm_total"]) / tot), hexc("#3b82f6")},
                    {static_cast<float>(D(w["group_total"]) / tot), hexc("#f59e0b")}})
        ->margin = Pad(0, 12, 0, 10);
    Box* leg = ui::row(sp, 4);
    leg->align = Align::Start;
    for (auto& [col, name, key] : std::vector<std::tuple<const char*, const char*, const char*>>{
             {"#22c55e", "Servers", "server_total"}, {"#3b82f6", "DMs", "dm_total"}, {"#f59e0b", "Group chats", "group_total"}}) {
        app.label(leg, "\xE2\x97\x8F", F().body, Ink([k = std::string(key)] { return shade(k == "server_total" ? 1 : k == "dm_total" ? 0 : 2); }));
        (void)col;
        auto* l = app.label(leg, std::string(name) + "  " + n(I(w[key])) + "  (" + pct(I(w[key]), tot) + "%)", F().small,
                            Ink(&Theme::muted));
        l->margin.r = 14;
    }

    const Json& people = w["people"];
    const Json& servers = w["servers"];
    const Json& fun = w["fun"];
    const Json& voice = w["voice"];
    double created = u["created"].as_num(0);
    double age_y = (unix_now() - (created > 0 ? created : unix_now())) / (365.25 * 86400);
    int64_t streak = fun["streak"][size_t(0)].as_int();
    int talked = 0, messaged = 0;
    for (auto& x : servers.arr()) talked += I(x["count"]) ? 1 : 0;
    for (auto& x : people.arr()) messaged += I(x["mine"]) ? 1 : 0;
    bool has_em = fun.contains("emoji_total");
    tiles(box, {
                   {std::to_string(talked) + " / " + std::to_string(I(w["guild_count"])), "servers you talked in",
                    G(0xE774), hexc("#22c55e")},
                   {n(messaged), "people you messaged", G(0xE716), hexc("#3b82f6")},
                   {n(I(w["received_dm"])), "DMs you received", G(0xE8BD), hexc("#ec4899")},
                   {D(voice["total"]) > 0 ? fmt_hm(D(voice["total"])) : "0 min", "on voice and calls", G(0xE720),
                    hexc("#06b6d4")},
                   {has_em ? n(I(fun["emoji_total"])) : std::to_string(I(fun["avg_len"])) + " chars",
                    has_em ? "emoji you used" : "average message", G(0xE76E), hexc("#a855f7")},
                   {streak ? std::to_string(streak) + " days" : fmt_f(age_y, 1) + " years",
                    streak ? "longest daily streak" : "on Discord", G(0xE787), hexc("#f97316")},
                   {n(I(w["friends"])), "friends", G(0xE8FA), hexc("#f59e0b")},
                   {fmt_f(per_day, 0), "messages a day", G(0xE823), hexc("#ef4444")},
               });

    Box* grid = ui::row(box, 14);
    grid->margin.t = 14;
    grid->cross = Align::Fill;
    for (int colx = 0; colx < 2; ++colx) {
        Card* c = grid->add<Card>();
        c->flex = 1;
        app.eyebrow(c, colx == 0 ? "Top people" : "Top servers")->margin.b = 6;
        int j = 0;
        const Json& list = colx == 0 ? people : servers;
        for (auto& x : list.arr()) {
            int64_t cnt = colx == 0 ? I(x["mine"]) + I(x["theirs"]) : I(x["count"]);
            if (!cnt) continue;
            Box* r = ui::row(c, 0);
            r->margin.t = 8;
            auto* num = app.label(r, std::to_string(j + 1), F().h2, Ink(&Theme::faint));
            num->fixed_w = 26;
            Widget* pic = colx == 0 ? user_pic(r, x["id"].str(), 40, x["name"].str(), x)
                                    : guild_pic(r, x["id"].str(), 40, x["name"].str(), x);
            pic->margin = Pad(4, 0, 12, 0);
            app.label(r, x["name"].str(), F().bodyb)->flex = 1;
            app.label(r, n(cnt), F().small, Ink(&Theme::muted));
            if (++j >= 3) break;
        }
        if (!j) {
            Box* r = ui::row(c, 0);
            r->margin.t = 8;
            app.label(r, "1", F().h2, Ink(&Theme::faint))->fixed_w = 26;
            app.label(r, "none", F().bodyb);
        }
    }
}

void WrappedUi::fill_people(Box* box, const Json& w) {
    Card* q = box->add<Card>();
    app.eyebrow(q, "Check someone");
    Box* qr = ui::row(q, 10);
    qr->margin.t = 10;
    auto* fld = qr->add<Field>(&app.v_wr_who);
    fld->placeholder = "User ID";
    fld->flex = 1;
    fld->fixed_w = -1;
    fld->on_enter_key = [this] { look_up(app.v_wr_who.get()); };
    qr->add<Button>("Check", [this] { look_up(app.v_wr_who.get()); }, Button::Primary, glyph::SEARCH, 38);
    d->who_box = col(q);
    fill_who();
    app.section(box, "Your DMs");

    std::vector<const Json*> people;
    for (auto& p : w["people"].arr())
        if (I(p["mine"]) + I(p["theirs"]) && people.size() < 40) people.push_back(&p);
    Card* c = box->add<Card>();
    if (people.empty()) app.label(c, "No DMs in this period.", F().body, Ink(&Theme::muted));
    int64_t top = 1;
    for (auto* p : people) top = std::max(top, I((*p)["mine"]) + I((*p)["theirs"]));
    int i = 0;
    for (auto* pp : people) {
        const Json& p = *pp;
        ++i;
        Color col = VIVID[(i - 1) % VIVID.size()];
        std::string sub = "you " + n(I(p["mine"])) + "  \xC2\xB7  them " + n(I(p["theirs"]));
        if (I(p["call_secs"])) sub += "  \xC2\xB7  calls " + fmt_hm(D(p["call_secs"]));
        std::string id = p["id"].str(), name = p["name"].str();
        Json entry = p;
        rank_row(c, i, name, sub, n(I(p["mine"]) + I(p["theirs"])),
                 {{static_cast<float>(D(p["mine"]) / top), col},
                  {static_cast<float>(D(p["theirs"]) / top), mix(T().card, col, 0.45f)}},
                 [this, id, name, entry](Widget* r) { return user_pic(r, id, 40, name, entry); }, i > 1,
                 {"Check", [this, id] { look_up(id); }});
    }
    std::vector<const Json*> close;
    for (auto* p : people)
        if (p->contains("streak") && close.size() < 3) close.push_back(p);
    if (!close.empty()) app.section(box, "Up close");
    int days = static_cast<int>(w["days"].as_int(365));
    for (auto* p : close) person_card(box, *p, days);

    std::vector<const Json*> groups;
    for (auto& g : w["groups"].arr())
        if ((I(g["count"]) || I(g["total"])) && groups.size() < 15) groups.push_back(&g);
    if (!groups.empty()) {
        app.section(box, "Group chats");
        Card* g = box->add<Card>();
        int64_t gt = 1;
        for (auto* x : groups) gt = std::max(gt, I((*x)["total"]) ? I((*x)["total"]) : I((*x)["count"]));
        int k = 0;
        for (auto* xp : groups) {
            const Json& x = *xp;
            ++k;
            int64_t total = I(x["total"]) ? I(x["total"]) : I(x["count"]);
            std::string sub = std::to_string(I(x["members"])) + " people";
            if (I(x["total"])) sub += "  \xC2\xB7  you " + n(I(x["count"])) + " of " + n(I(x["total"]));
            if (I(x["call_secs"])) sub += "  \xC2\xB7  calls " + fmt_hm(D(x["call_secs"]));
            Color tc = VIVID[(k + 3) % VIVID.size()];
            rank_row(g, k, x["name"].str(), sub, n(total),
                     {{static_cast<float>(D(x["count"]) / gt), hexc("#f59e0b")},
                      {static_cast<float>(std::max<int64_t>(0, total - I(x["count"]))) / gt,
                       mix(T().card, hexc("#f59e0b"), 0.45f)}},
                     [tc](Widget* r) -> Widget* {
                         return r->add<Painter>(40, 40, [tc](Canvas& cc, RectF rr) { paint_tile(cc, rr, G(0xE902), tc); });
                     },
                     k > 1);
            const Json& rn = x["renames"];
            if (!rn.empty()) {
                std::vector<std::string> names;
                size_t from = rn.size() > 6 ? rn.size() - 6 : 0;
                for (size_t q = from; q < rn.size(); ++q) names.push_back("\xE2\x80\x9C" + rn[q][size_t(2)].str() + "\xE2\x80\x9D");
                auto* l = app.label(g, "Renamed " + std::to_string(rn.size()) + "\xC3\x97: " + join(names, " \xE2\x86\x92 "),
                                    F().small, Ink(&Theme::faint), true);
                l->margin = Pad(80, 4, 0, 0);
            }
        }
    }
}

void WrappedUi::look_up(const std::string& raw) {
    if (d->who_running()) {
        d->who_scan->stop();
        return;
    }
    std::string uid;
    for (char c : raw)
        if (c >= '0' && c <= '9') uid += c;
    if (uid.size() < 15 || uid.size() > 22) {
        app.toast("That's not a Discord user ID.", glyph::WARN);
        return;
    }
    std::string tok = token();
    if (tok.empty()) {
        app.toast("Log in with Discord first.", glyph::WARN);
        return;
    }
    app.v_wr_who.set(uid);
    d->who_err.clear();
    d->who_frac = 0;
    d->who_label = "Looking them up\xE2\x80\xA6";
    App* a = &app;
    d->who_scan = std::make_shared<WrappedScan>(tok, days(), d->hidden, d->book, Json::object(), [a, this](ScanMsg m) {
        a->post([this, m] { on_who_msg(m); });
    });
    d->who_scan->set_target(uid);
    d->who_scan->start();
    fill_who();
}

void WrappedUi::on_who_msg(const ScanMsg& m) {
    switch (m.kind) {
    case ScanMsg::Progress:
        d->who_frac = m.total > 0 ? std::clamp(static_cast<float>(m.done) / m.total, 0.0f, 1.0f) : 0;
        d->who_label = m.label + (m.msgs ? "  \xC2\xB7  " + n(m.msgs) + " messages read" : "");
        if (d->who_lbl) d->who_lbl->set_text(d->who_label);
        if (d->who_bar) d->who_bar->invalidate();
        return;
    case ScanMsg::Done:
        d->who = m.result;
        d->pics.clear();
        break;
    case ScanMsg::Error: d->who_err = m.error; break;
    case ScanMsg::Stopped: d->who_err.clear(); break;
    }
    d->who_scan.reset();
    fill_who();
}

void WrappedUi::fill_who() {
    Box* box = d->who_box;
    if (!box || !app.built("wr_people")) return;
    d->who_lbl = nullptr;
    d->who_bar = nullptr;
    box->clear();
    if (d->who_running()) {
        d->who_lbl = app.label(box, d->who_label, F().small, Ink(&Theme::muted));
        d->who_lbl->margin.t = 14;
        d->who_bar = box->add<Painter>(-1, 6, [this](Canvas& c, RectF r) { paint_bar(c, r, {{d->who_frac, T().accent}}); });
        d->who_bar->align = Align::Fill;
        d->who_bar->margin.t = 8;
        auto* stop = box->add<Button>("Stop", [this] { look_up(""); }, Button::Chip, nullptr, 30);
        stop->margin.t = 12;
    } else if (!d->who_err.empty()) {
        app.label(box, d->who_err + ".", F().small, Ink(&Theme::muted))->margin.t = 12;
    } else if (d->who) {
        const Json& w = *d->who;
        const Json& u = w["user"];
        const Json& fun = w["fun"];
        std::string uid = u["id"].str(), name = u["name"].str();
        box->add<Separator>()->margin = Pad(0, 16, 0, 16);
        Box* head = ui::row(box, 14);
        user_pic(head, uid, 56, name, u);
        Box* tx = col(head);
        tx->flex = 1;
        app.label(tx, name, F().h2);
        std::string sub = "@" + u["username"].str();
        if (D(u["created"]) > 0) sub += "  \xC2\xB7  on Discord since " + fmt_date(D(u["created"]));
        app.label(tx, sub, F().small, Ink(&Theme::muted));
        if (!u["bio"].str().empty())
            app.label(tx, u["bio"].str(), F().small, Ink(&Theme::faint), true)->margin.t = 4;

        int talked = 0;
        for (auto& g : w["servers"].arr()) talked += I(g["count"]) ? 1 : 0;
        int64_t streak = fun["streak"][size_t(0)].as_int();
        Box* tl = col(box);
        tl->margin.t = 14;
        tiles(tl, {
                      {n(I(w["total"])), "messages in " + std::to_string(I(w["days"])) + " days", G(0xE8BD),
                       hexc("#a855f7")},
                      {n(I(w["dm_theirs"])), "sent to you  \xC2\xB7  you sent " + n(I(w["dm_mine"])), G(0xE716),
                       hexc("#3b82f6")},
                      {std::to_string(talked) + " / " + std::to_string(w["servers"].size()), "shared servers they talk in",
                       G(0xE774), hexc("#22c55e")},
                      {streak ? std::to_string(streak) + " days" : n(I(fun["active_days"])),
                       streak ? "longest daily streak" : "active days", G(0xE787), hexc("#f97316")},
                  });
        if (!I(fun["n"])) {
            app.label(box, "No messages from them that you can see in this period.", F().small, Ink(&Theme::muted))
                ->margin.t = 12;
            bump_layout_gen();
            app.relayout();
            return;
        }
        const Json& words = fun["words"];
        if (!words.empty()) {
            app.eyebrow(box, "Words they keep saying")->margin.t = 18;
            Box* wb = col(box);
            wb->margin.t = 8;
            std::vector<std::pair<std::string, std::string>> items;
            for (size_t i = 0; i < words.size() && i < 24; ++i)
                items.emplace_back(words[i][size_t(0)].str(), n(I(words[i][size_t(1)])));
            chips(wb, items);
        }
        const Json& em = fun["emoji"];
        if (!em.empty()) {
            app.eyebrow(box, "Their emoji")->margin.t = 18;
            Json first = Json::array();
            for (size_t i = 0; i < em.size() && i < 16; ++i) first.push_back(em[i]);
            emoji_grid(box, first, 8, 44, 36);
        }
        const Json& hours = fun["hours"];
        if (hours.size() == 24 && sum_of(hours) > 0) {
            app.eyebrow(box, "When they talk")->margin.t = 18;
            std::vector<double> hv;
            std::vector<std::string> hl;
            for (int i = 0; i < 24; ++i) {
                hv.push_back(D(hours[size_t(i)]));
                hl.push_back(two(i));
            }
            chart(box, hv, hl, 3, 100);
            std::string day = fun["days"].size() == 7 ? WEEKDAYS[argmax(fun["days"], 7)] : "";
            std::string line = "Most active around " + two(argmax(hours, 24)) + ":00";
            if (!day.empty()) line += ", mostly on " + day + "s";
            line += "  \xC2\xB7  " + std::to_string(I(fun["night_pct"])) + "% after midnight";
            line += "  \xC2\xB7  " + std::to_string(I(fun["avg_len"])) + " characters a message";
            app.label(box, line, F().small, Ink(&Theme::muted), true);
        }
        std::vector<const Json*> srv;
        for (auto& g : w["servers"].arr())
            if (I(g["count"]) && srv.size() < 8) srv.push_back(&g);
        if (!srv.empty()) {
            app.eyebrow(box, "Where they write")->margin.t = 18;
            Box* sb = col(box);
            sb->margin.t = 8;
            int64_t top = std::max<int64_t>(1, I((*srv[0])["count"]));
            int i = 0;
            for (auto* gp : srv) {
                const Json& g = *gp;
                ++i;
                std::string gid = g["id"].str(), gname = g["name"].str();
                Json entry = g;
                rank_row(sb, i, gname, "", n(I(g["count"])),
                         {{static_cast<float>(D(g["count"]) / top), VIVID[(i + 1) % VIVID.size()]}},
                         [this, gid, gname, entry](Widget* r) { return guild_pic(r, gid, 32, gname, entry); }, i > 1);
            }
        }
        const Json& men = fun["mentions"];
        if (!men.empty()) {
            app.eyebrow(box, "Who they @ the most")->margin.t = 18;
            std::vector<std::pair<std::string, std::string>> items;
            for (size_t i = 0; i < men.size() && i < 10; ++i) {
                std::string mid = men[i][size_t(0)].str();
                items.emplace_back("@" + w["users"][mid]["name"].str("?"), n(I(men[i][size_t(1)])));
            }
            Box* mb = col(box);
            mb->margin.t = 8;
            chips(mb, items);
        }
    }
    bump_layout_gen();
    app.relayout();
}

void WrappedUi::person_card(Box* box, const Json& p, int days) {
    Card* c = box->add<Card>();
    c->margin.b = 14;
    Box* head = ui::row(c, 14);
    user_pic(head, p["id"].str(), 56, p["name"].str(), p);
    Box* tx = col(head);
    tx->flex = 1;
    app.label(tx, p["name"].str(), F().h2);
    std::vector<std::string> bits;
    if (!p["username"].str().empty()) bits.push_back("@" + p["username"].str());
    if (p["friend_since"].is_number()) {
        double fs_ = D(p["friend_since"]);
        bits.push_back("friends since " + fmt_date(fs_) + " (" + fmt_f((unix_now() - fs_) / (365.25 * 86400), 1) +
                       " years)");
    }
    if (!p["nick"].str().empty()) bits.push_back("your nickname: " + p["nick"].str());
    app.label(tx, join(bits, "  \xC2\xB7  "), F().small, Ink(&Theme::muted));

    int64_t both = I(p["mine"]) + I(p["theirs"]);
    std::vector<std::pair<std::string, std::string>> facts = {
        {"Messages", n(both) + "  (you " + n(I(p["mine"])) + " \xC2\xB7 them " + n(I(p["theirs"])) + ")"}};
    if (I(p["active_days"])) facts.emplace_back("Talked on", n(I(p["active_days"])) + " of " + std::to_string(days) + " days");
    if (I(p["streak"]))
        facts.emplace_back("Longest streak", std::to_string(I(p["streak"])) + " days in a row" +
                                                 (p["streak_end"].str().empty()
                                                      ? ""
                                                      : " (until " + fmt_date_ymd(p["streak_end"].str()) + ")"));
    int64_t st = I(p["starts_me"]) + I(p["starts_them"]);
    if (st) {
        int64_t pc = I(p["starts_me"]) * 100 / st;
        facts.emplace_back("Who texts first", pc >= 50 ? "You start " + std::to_string(pc) + "% of your conversations"
                                                       : "They start " + std::to_string(100 - pc) + "% of your conversations");
    }
    if (p["reply_me"].is_number() || p["reply_them"].is_number())
        facts.emplace_back("Typical reply", "you " + fmt_gap(D(p["reply_me"]), p["reply_me"].is_number()) +
                                                "  \xC2\xB7  them " + fmt_gap(D(p["reply_them"]), p["reply_them"].is_number()));
    if (I(p["calls"])) {
        const Json& lc = p["longest_call"];
        facts.emplace_back("Calls", n(I(p["calls"])) + " calls \xC2\xB7 " + fmt_hm(D(p["call_secs"])) +
                                        (lc.is_array() ? " \xC2\xB7 longest " + fmt_hm(D(lc[size_t(0)])) + " (" +
                                                             fmt_date(D(lc[size_t(1)])) + ")"
                                                       : ""));
    }
    if (I(p["missed_me"]) || I(p["missed_them"]))
        facts.emplace_back("Missed calls", "you missed " + std::to_string(I(p["missed_me"])) + " \xC2\xB7 they missed " +
                                               std::to_string(I(p["missed_them"])));
    if (p["first"].is_number()) facts.emplace_back("First message in the period", fmt_date(D(p["first"])));
    Box* grid = col(c, 10);
    grid->margin.t = 14;
    Box* r = nullptr;
    for (size_t k = 0; k < facts.size(); ++k) {
        if (k % 2 == 0) {
            r = ui::row(grid, 12);
            r->cross = Align::Start;
        }
        Box* cell = col(r);
        cell->flex = 1;
        app.label(cell, upper(facts[k].first), F().tiny, Ink(&Theme::faint));
        app.label(cell, facts[k].second, F().bodyb, Ink(&Theme::text), true);
    }
    if (r && facts.size() % 2) r->add<Spacer>(0, 0)->flex = 1;
    for (auto& [title, key] : std::vector<std::pair<const char*, const char*>>{
             {"Your emoji with them", "emoji_me"}, {"Their favourite emoji", "emoji_them"}}) {
        const Json& items = p[key];
        if (items.empty()) continue;
        Box* row = ui::row(c, 3);
        row->margin.t = 4;
        app.label(row, upper(title), F().tiny, Ink(&Theme::faint))->fixed_w = 170;
        int q = 0;
        for (auto& it : items.arr()) {
            if (q++ >= 6) break;
            std::string e = it[size_t(0)].str();
            row->add<EmojiPic>(26, e, emoji_img(e));
            app.label(row, n(I(it[size_t(1)])), F().small, Ink(&Theme::muted))->margin.r = 12;
        }
    }
}

void WrappedUi::fill_voice(Box* box, const Json& w) {
    const Json& v = w["voice"];
    double total = D(v["total"]);
    std::string head = total > 0 ? fmt_hm(total) : "0 min";
    std::string sub = "calls in DMs and groups " + fmt_hm(D(v["call_secs"])) + "  \xC2\xB7  server voice " +
                      fmt_hm(D(v["server_secs"])) +
                      (v["tracked_since"].is_number() ? " (tracked since " + fmt_date(D(v["tracked_since"])) + ")" : "");
    box->add<Banner>(170, STORY_THEMES[6], [=](Canvas& c, RectF r) {
        float x = r.x + 30;
        c.text("ON VOICE AND CALLS", F().tiny, {x, r.y + 34, r.w - 60, 16}, T().faint);
        c.text(head, F().hero, {x, r.y + 48, r.w - 60, 70}, T().text, HAlign::Left, VAlign::Middle);
        c.text(sub, F().body, {x, r.y + 120, r.w - 60, 40}, T().muted, HAlign::Left, VAlign::Top, true);
    });

    Card* tc = box->add<Card>();
    tc->margin.t = 14;
    app.row(tc, "Track voice chats",
            "Counts server voice time from now on.",
            std::make_unique<Toggle>(&app.v_wr_voice), false);
    d->vc_lbl = app.label(tc, "", F().small, Ink(&Theme::muted));
    d->vc_lbl->margin.t = 10;
    auto* rb = tc->add<Button>("Refresh", [this] { voice_refresh(); }, Button::Chip, glyph::REFRESH, 30);
    rb->align = Align::Start;
    rb->margin.t = 10;

    std::vector<const Json*> vw;
    for (auto& x : v["with"].arr())
        if (vw.size() < 30) vw.push_back(&x);
    app.section(box, "Who you talked to");
    Card* c = box->add<Card>();
    if (vw.empty())
        app.label(c,
                  "Nobody yet. Calls in your DMs and group chats show up after a scan; server voice channels as soon "
                  "as you sit in one while voice tracking is on.",
                  F().body, Ink(&Theme::muted), true);
    double top = 1;
    for (auto* x : vw) top = std::max(top, D((*x)["total"]));
    int i = 0;
    for (auto* xp : vw) {
        const Json& x = *xp;
        ++i;
        std::vector<std::string> b;
        if (D(x["calls"]) > 0) b.push_back("calls " + fmt_hm(D(x["calls"])));
        if (D(x["server"]) > 0) b.push_back("servers " + fmt_hm(D(x["server"])));
        std::string id = x["id"].str(), name = x["name"].str("?");
        rank_row(c, i, name, join(b, "  \xC2\xB7  "), fmt_hm(D(x["total"])),
                 {{static_cast<float>(D(x["calls"]) / top), hexc("#06b6d4")},
                  {static_cast<float>(D(x["server"]) / top), hexc("#a855f7")}},
                 [this, id, name](Widget* r) { return user_pic(r, id, 40, name); }, i > 1);
    }
    if (!vw.empty()) {
        Box* leg = ui::row(c, 4);
        leg->align = Align::Start;
        leg->margin.t = 12;
        int li = 0;
        for (auto& [col, name] : std::vector<std::pair<const char*, const char*>>{
                 {"#06b6d4", "DM & group calls"}, {"#a855f7", "server voice channels"}}) {
            (void)col;
            app.label(leg, "\xE2\x97\x8F", F().body, Ink([k = li++] { return shade(k); }));
            app.label(leg, name, F().small, Ink(&Theme::muted))->margin.r = 14;
        }
    }

    if (I(v["calls"]) || I(v["missed_me"]) || I(v["missed_them"])) {
        const Json& lc = v["longest_call"];
        const Json& users = w["users"];
        std::vector<std::string> who;
        if (lc.is_array())
            for (auto& u : lc[size_t(2)].arr())
                if (who.size() < 3) who.push_back(users[u.str()]["name"].str("?"));
        std::string whos = join(who, ", ");
        app.section(box, "Calls");
        tiles(box, {
                       {n(I(v["calls"])), "calls you were in", G(0xE717), hexc("#06b6d4")},
                       {fmt_hm(D(v["call_secs"])), "on calls", G(0xE823), hexc("#3b82f6")},
                       {lc.is_array() ? fmt_hm(D(lc[size_t(0)])) : "0 min",
                        "longest call" + (whos.empty() ? std::string() : " \xC2\xB7 " + whos) +
                            (lc.is_array() ? " \xC2\xB7 " + fmt_date(D(lc[size_t(1)])) : ""),
                        G(0xE734), hexc("#a855f7")},
                       {std::to_string(I(v["missed_me"])) + " / " + std::to_string(I(v["missed_them"])),
                        "calls you missed / they missed", G(0xE7BA), hexc("#ef4444")},
                   });
        std::vector<std::pair<std::string, double>> months;
        for (auto& [k, val] : v["call_months"].items()) months.emplace_back(k, val.as_num());
        std::sort(months.begin(), months.end());
        if (months.size() > 1) {
            Card* mc = box->add<Card>();
            mc->margin.t = 14;
            app.label(mc, months.size() > 24 ? "Call time by year" : "Call time by month", F().bodyb);
            std::vector<double> vals;
            std::vector<std::string> labels;
            month_bars(months, vals, labels);
            chart(mc, vals, labels);
        }
    }

    double sv = D(v["server_secs"]);
    if (sv > 0) {
        app.section(box, "Server voice");
        auto pc = [&](double x) { return fmt_pct0(x * 100 / std::max(1.0, sv)) + "%"; };
        int64_t vdays = I(v["vc_days"]);
        double sv_stream = D(v["stream"]) + D(v["video"]);
        tiles(box, {
                       {fmt_hm(sv), "in voice channels on " + std::to_string(vdays) + (vdays == 1 ? " day" : " days"),
                        G(0xE720), hexc("#a855f7")},
                       {pc(D(v["alone"])), "of it alone in the channel", G(0xE77B), hexc("#64748b")},
                       {pc(D(v["muted"])), "muted", G(0xE74F), hexc("#f59e0b")},
                       {sv_stream > 0 ? fmt_hm(sv_stream) : "0 min", "streaming or on camera", G(0xE714),
                        hexc("#ec4899")},
                   });
        const Json& ls = v["longest_session"];
        if (ls.is_object())
            app.label(box,
                      "Longest session: " + fmt_hm(D(ls["e"]) - D(ls["s"])) + " on " + fmt_date(D(ls["s"])) +
                          " with up to " + std::to_string(I(ls["p"])) + " other people.",
                      F().small, Ink(&Theme::muted))
                ->margin.t = 10;
        for (int part = 0; part < 2; ++part) {
            const Json& rows = part == 0 ? v["guilds"] : v["chans"];
            if (rows.empty()) continue;
            app.section(box, part == 0 ? "Voice servers" : "Voice channels");
            Card* cc = box->add<Card>();
            double tv = 1;
            for (auto& r : rows.arr()) tv = std::max(tv, D(r.arr().back()));
            int k = 0;
            for (auto& r : rows.arr()) {
                if (++k > 10) break;
                double secs = D(r.arr().back());
                Color bc = VIVID[(k + 4) % VIVID.size()];
                if (part == 0) {
                    std::string gid = r[size_t(0)].str(), name = r[size_t(1)].str();
                    rank_row(cc, k, name, "", fmt_hm(secs), {{static_cast<float>(secs / tv), bc}},
                             [this, gid, name](Widget* p) { return guild_pic(p, gid, 36, name); }, k > 1);
                } else {
                    rank_row(cc, k, "#" + r[size_t(1)].str(), r[size_t(2)].str(), fmt_hm(secs),
                             {{static_cast<float>(secs / tv), bc}},
                             [](Widget* p) -> Widget* {
                                 return p->add<Painter>(32, 32, [](Canvas& c2, RectF rr) {
                                     paint_tile(c2, rr, G(0xE767), hexc("#a855f7"));
                                 });
                             },
                             k > 1);
                }
            }
        }
    }
}

void WrappedUi::fill_servers(Box* box, const Json& w) {
    std::vector<const Json*> servers;
    for (auto& x : w["servers"].arr())
        if (I(x["count"]) && servers.size() < 40) servers.push_back(&x);
    Card* c = box->add<Card>();
    if (servers.empty()) app.label(c, "You didn't post in any server in this period.", F().body, Ink(&Theme::muted));
    int64_t top = 1;
    for (auto* x : servers) top = std::max(top, I((*x)["count"]));
    int64_t tot = std::max<int64_t>(1, I(w["server_total"]));
    int i = 0;
    for (auto* xp : servers) {
        const Json& x = *xp;
        ++i;
        std::string fav = x["channels"][size_t(0)]["name"].str();
        if (fav == "unknown channel") fav.clear();
        std::string sub = fmt_pct0(D(x["count"]) * 100 / tot) + "%" + (fav.empty() ? "" : "  \xC2\xB7  mostly #" + fav);
        std::string id = x["id"].str(), name = x["name"].str();
        Json entry = x;
        rank_row(c, i, name, sub, n(I(x["count"])),
                 {{static_cast<float>(D(x["count"]) / top), VIVID[(i + 1) % VIVID.size()]}},
                 [this, id, name, entry](Widget* r) { return guild_pic(r, id, 40, name, entry); }, i > 1);
    }
    const Json& chs = w["channels"];
    if (!chs.empty()) {
        bool v2 = false;
        for (auto& x : chs.arr()) v2 = v2 || x.contains("server");
        app.section(box, v2 ? "Top channels" : "Favourite channels in " + w["top_server"].str());
        Card* g = box->add<Card>();
        int64_t ct = 1;
        for (auto& x : chs.arr()) ct = std::max(ct, I(x["count"]));
        int k = 0;
        for (auto& x : chs.arr()) {
            if (++k > 15) break;
            std::string cname = x["name"].str(), server = x["server"].str(), gid = x["gid"].str();
            bool named = !cname.empty() && cname != "unknown channel";
            const Json* gentry = nullptr;
            for (auto& s : w["servers"].arr())
                if (s["id"].str() == gid) gentry = &s;
            Json ge = gentry ? *gentry : Json();
            rank_row(g, k, named ? "#" + cname : server, named ? server : "a channel", n(I(x["count"])),
                     {{static_cast<float>(D(x["count"]) / ct), Color()}},
                     [this, gid, server, ge](Widget* p) -> Widget* {
                         if (gid.empty())
                             return p->add<Painter>(32, 32, [](Canvas& c2, RectF rr) { paint_tile(c2, rr, G(0xE8BD), Color()); });
                         return guild_pic(p, gid, 32, server, ge);
                     },
                     k > 1);
        }
    }
}

void WrappedUi::fill_fun(Box* box, const Json& w) {
    const Json& fun = w["fun"];
    bool exact = fun["exact"].truthy();
    const Json& em = fun["emoji"];
    Card* c = box->add<Card>();
    app.eyebrow(c, "Your emoji");
    std::string cap = exact ? "Counted in all " + n(I(fun["n"])) + " messages you sent: " + n(I(fun["emoji_total"])) +
                                  " emoji, " + n(I(fun["emoji_unique"])) + " different ones."
                            : "From a sample of your newest messages. Scan again for exact numbers.";
    app.label(c, cap, F().small, Ink(&Theme::faint), true)->margin.t = 2;
    if (em.empty()) app.label(c, "No emoji in this period.", F().body, Ink(&Theme::muted))->margin.t = 8;
    Json first24 = Json::array();
    for (size_t i = 0; i < em.size() && i < 24; ++i) first24.push_back(em[i]);
    emoji_grid(c, first24);

    if (!fun["reacts"].empty()) {
        app.section(box, "Your reactions");
        Card* r = box->add<Card>();
        app.label(r,
                  n(I(fun["reacts_total"])) +
                      " reactions you added in your DMs and group chats (and on your own server messages).",
                  F().small, Ink(&Theme::faint), true);
        Json first16 = Json::array();
        for (size_t i = 0; i < fun["reacts"].size() && i < 16; ++i) first16.push_back(fun["reacts"][i]);
        emoji_grid(r, first16, 8, 44, 36);
    }

    const Json& cnt = fun["counts"];
    if (cnt.is_object()) {
        app.section(box, "Your habits");
        tiles(box, {
                       {n(I(cnt["laughs"])), "messages where you laughed", G(0xE76E), hexc("#ec4899")},
                       {n(I(cnt["questions"])), "questions asked", G(0xE897), hexc("#3b82f6")},
                       {n(I(cnt["images"])), "pictures sent", G(0xE722), hexc("#22c55e")},
                       {n(I(cnt["gifs"])), "GIFs sent", G(0xE714), hexc("#a855f7")},
                       {n(I(cnt["links"])), "messages with links", G(0xE71B), hexc("#06b6d4")},
                       {n(I(cnt["voice_msgs"])), "voice messages", G(0xE720), hexc("#f97316")},
                       {n(I(cnt["stickers"])), "stickers", G(0xE8EC), hexc("#f59e0b")},
                       {n(I(cnt["edited"])), "messages you edited", G(0xE70F), hexc("#64748b")},
                       {n(I(cnt["caps"])), "messages IN ALL CAPS", G(0xE8D2), hexc("#ef4444")},
                       {n(I(cnt["replies"])), "replies", G(0xE8CA), hexc("#84cc16")},
                       {n(I(fun["got_reacts"])), "reactions your messages got", G(0xEB51), hexc("#ec4899")},
                       {n(I(fun["unique_words"])), "different words you used", G(0xE8D2), hexc("#a855f7")},
                   });
    }

    const Json& users = w["users"];

    std::vector<std::pair<const char*, const Json*>> cols;
    if (!fun["mentions"].empty()) cols.emplace_back("People you @ the most", &fun["mentions"]);
    if (!fun["replied"].empty()) cols.emplace_back("People you reply to", &fun["replied"]);
    if (!cols.empty()) {
        app.section(box, "In servers");
        Box* grid = ui::row(box, 14);
        grid->cross = Align::Fill;
        for (auto& [title, rows] : cols) {
            Card* cc = grid->add<Card>();
            cc->flex = 1;
            app.eyebrow(cc, title)->margin.b = 4;
            int j = 0;
            for (auto& x : rows->arr()) {
                if (j++ >= 6) break;
                std::string uid = x[size_t(0)].str();
                std::string name = users[uid]["name"].str("?");
                Box* r = ui::row(cc, 10);
                r->margin.t = 8;
                user_pic(r, uid, 32, name);
                app.label(r, name, F().bodyb)->flex = 1;
                app.label(r, n(I(x[size_t(1)])), F().small, Ink(&Theme::muted));
            }
        }
        if (cols.size() == 1) grid->add<Spacer>(0, 0)->flex = 1;
    }

    const Json& words = fun["words"];
    if (!words.empty()) {
        app.section(box, "Words you kept saying");
        Card* c2 = box->add<Card>();
        std::vector<std::pair<std::string, std::string>> items;
        for (size_t i = 0; i < words.size() && i < 30; ++i)
            items.emplace_back(words[i][size_t(0)].str(), n(I(words[i][size_t(1)])));
        chips(c2, items);
    }
    bool old_stickers = !fun["stickers"].empty() && fun["stickers"][size_t(0)].size() < 3;
    bool old_gifs = !fun.contains("gif_top") && I(fun["counts"]["gifs"]) > 0;
    if (old_stickers || old_gifs) {
        Card* hc = box->add<Card>();
        auto* hr = hc->add<Box>(Box::Row, 12);
        hr->cross = Align::Center;
        auto* ht = hr->add<Box>(Box::Col, 2);
        ht->flex = 1;
        app.label(ht, "Scan again to see your stickers and GIFs", F().bodyb);
        app.label(ht, "These results are from an older scan that only kept sticker names. A new scan saves the pictures and your most used GIFs.",
                  F().small, Ink(&Theme::muted), true);
        hr->add<Button>("Scan again", [this] { app.post([this] { app.show_page("wr_scan"); }); }, Button::Secondary);
    }
    if (!fun["gif_top"].empty()) {
        app.section(box, "Your GIFs");
        std::vector<PicTile> t;
        for (auto& g : fun["gif_top"].arr())
            t.push_back({wrapped_pic("gif:" + g[size_t(0)].str()), "", n(I(g[size_t(1)]))});
        pic_grid(box->add<Card>(), t);
    }
    if (!fun["stickers"].empty()) {
        app.section(box, "Your stickers");
        std::vector<PicTile> t;
        for (auto& st : fun["stickers"].arr()) {
            std::string id = st[size_t(2)].str();
            t.push_back({id.empty() ? nullptr : wrapped_pic("s:" + id), st[size_t(0)].str(), n(I(st[size_t(1)]))});
        }
        pic_grid(box->add<Card>(), t);
    }
    if (!fun["domains"].empty()) {
        app.section(box, "Links you shared");
        Card* c4 = box->add<Card>();
        std::vector<std::pair<std::string, std::string>> it;
        const Json& items = fun["domains"];
        for (size_t i = 0; i < items.size() && i < 10; ++i)
            it.emplace_back(items[i][size_t(0)].str(), n(I(items[i][size_t(1)])));
        chips(c4, it);
    }

    const Json& hours = fun["hours"];
    const Json& wdays = fun["days"];
    if (hours.size() == 24 && sum_of(hours) > 0) {
        app.section(box, "When you talk");
        Card* c3 = box->add<Card>();
        app.label(c3, "Hour of the day", F().bodyb);
        std::vector<double> hv;
        std::vector<std::string> hl;
        for (int i = 0; i < 24; ++i) {
            hv.push_back(D(hours[size_t(i)]));
            hl.push_back(two(i));
        }
        chart(c3, hv, hl, 3);
        app.label(c3, "Day of the week", F().bodyb);
        std::vector<double> dv;
        std::vector<std::string> dl;
        for (int i = 0; i < 7; ++i) {
            dv.push_back(D(wdays[size_t(i)]));
            dl.push_back(std::string(WEEKDAYS[i]).substr(0, 3));
        }
        chart(c3, dv, dl);
        const Json& months = fun["months"];
        if (months.size() > 1) {
            app.label(c3, months.size() > 24 ? "Year" : "Month", F().bodyb);
            std::vector<std::pair<std::string, double>> mp;
            for (auto& m : months.arr()) mp.emplace_back(m[size_t(0)].str(), D(m[size_t(1)]));
            std::vector<double> mv;
            std::vector<std::string> ml;
            month_bars(mp, mv, ml);
            chart(c3, mv, ml);
        }
        if (fun.contains("night_pct"))
            app.label(c3,
                      std::to_string(I(fun["night_pct"])) + "% between midnight and 5 AM  \xC2\xB7  " +
                          std::to_string(I(fun["weekend_pct"])) + "% on weekends",
                      F().small, Ink(&Theme::muted));
        else if (!exact)
            app.label(c3, "From a sample of " + n(I(fun["n"])) + " of your newest messages.", F().small,
                      Ink(&Theme::faint));
    }
}

void WrappedUi::fill_profiles(Box* box, const Json& w) {
    Json book = d->book->snapshot();
    const Json& hid_src = book["users"];
    std::vector<std::pair<std::string, const Json*>> recs;
    for (auto& [uid, r] : hid_src.items())
        if (!d->hidden.count(uid)) recs.emplace_back(uid, &r);
    std::string me = w["user"]["id"].str();
    auto name_of = [](const Json& r) {
        std::string g = r["cur"]["global_name"].str();
        if (!g.empty()) return g;
        std::string u = r["cur"]["username"].str();
        return u.empty() ? std::string("?") : u;
    };
    struct Ev {
        const Json* e;
        std::string uid;
        const Json* r;
    };
    std::vector<Ev> events;
    for (auto& [uid, r] : recs)
        for (auto& e : (*r)["hist"].arr()) events.push_back({&e, uid, r});
    std::stable_sort(events.begin(), events.end(),
                     [](const Ev& a, const Ev& b) { return (*a.e)["t"].as_num() > (*b.e)["t"].as_num(); });
    Card* top = box->add<Card>();
    app.label(top,
              "Watching " + n(static_cast<int64_t>(recs.size())) + (recs.size() == 1 ? " profile since " : " profiles since ") + fmt_date(D(book["start"])) +
                  "  \xC2\xB7  " + n(static_cast<int64_t>(events.size())) + " changes so far.",
              F().body, Ink(&Theme::text), true);
    app.label(top,
              "Discord keeps no profile history, so it starts the first time Yoizentra sees someone: at every scan and "
              "live while voice tracking is on. Old avatars are saved so you can still see them after a change.",
              F().small, Ink(&Theme::muted), true)
        ->margin.t = 4;
    auto* cb = top->add<Button>("Clear profile history", [this] { clear_profiles(); }, Button::Chip, nullptr, 30);
    cb->align = Align::Start;
    cb->margin.t = 12;

    app.section(box, "Recent changes");
    Card* ch = box->add<Card>();
    if (events.empty())
        app.label(ch, "No changes yet.",
                  F().body, Ink(&Theme::muted), true);
    static const std::map<std::string, std::string> labels = {{"global_name", "display name"},
                                                              {"username", "username"},
                                                              {"bio", "bio"},
                                                              {"pronouns", "pronouns"},
                                                              {"tag", "server tag"}};
    auto img_name = [](const std::string& uid, const std::string& h) -> std::string {
        if (h.empty()) return "";
        std::error_code ec;
        return fs::exists(profile_img_dir() / (uid + "_" + h + ".png"), ec) ? "pi:" + uid + "_" + h + ".png" : "";
    };
    for (size_t i = 0; i < events.size() && i < 60; ++i) {
        const Json& e = *events[i].e;
        const std::string& uid = events[i].uid;
        if (i) ch->add<Separator>()->margin = Pad(0, 10, 0, 10);
        Box* row = ui::row(ch, 6);
        row->cross = Align::Start;
        std::string nm = uid == me ? "You" : name_of(*events[i].r);
        std::string whose = uid == me ? "your" : "their";
        std::string f = e["f"].str(), text;
        if (f == "avatar") {
            for (auto* hk : {"o", "n"}) {
                std::string h = e[hk].str();
                row->add<Avatar>(36, pic_file(img_name(uid, h), 36), nm, uid + h, 0.5f);
            }
            text = nm + " changed " + whose + " avatar";
        } else {
            user_pic(row, uid, 36, nm);
            std::string old = e["o"].str(), nw = e["n"].str();
            if (old.empty()) old = "nothing";
            if (nw.empty()) nw = "nothing";
            if (f == "bio") text = nm + " changed " + whose + " bio: \xE2\x80\x9C" + u8_head(nw, 160) + "\xE2\x80\x9D";
            else
                text = nm + " changed " + whose + " " + (labels.count(f) ? labels.at(f) : f) + ": \xE2\x80\x9C" + old +
                       "\xE2\x80\x9D \xE2\x86\x92 \xE2\x80\x9C" + nw + "\xE2\x80\x9D";
        }
        Box* tx = col(row);
        tx->flex = 1;
        tx->margin.l = 8;
        app.label(tx, text, F().bodyb, Ink(&Theme::text), true);
        app.label(tx, fmt_date(D(e["t"])) + "  \xC2\xB7  " + ago(D(e["t"])), F().small, Ink(&Theme::faint));
    }

    struct Gal {
        std::string uid;
        const Json* r;
        std::vector<std::string> seq;
    };
    std::vector<Gal> gal;
    for (auto& [uid, r] : recs) {
        std::vector<std::string> seq;
        auto push = [&](const std::string& h) {
            if (!h.empty() && std::find(seq.begin(), seq.end(), h) == seq.end()) seq.push_back(h);
        };
        for (auto& e : (*r)["hist"].arr())
            if (e["f"].str() == "avatar") push(e["o"].str());
        push((*r)["cur"]["avatar"].str());
        std::vector<std::string> ok;
        for (auto& h : seq)
            if (!img_name(uid, h).empty()) ok.push_back(h);
        if (ok.size() >= 2) gal.push_back({uid, r, ok});
    }
    if (!gal.empty()) {
        app.section(box, "Avatar history");
        Card* ga = box->add<Card>();
        for (size_t i = 0; i < gal.size() && i < 20; ++i) {
            if (i) ga->add<Separator>()->margin = Pad(0, 10, 0, 10);
            std::string nm = gal[i].uid == me ? "You" : name_of(*gal[i].r);
            app.label(ga, nm, F().bodyb);
            Box* row = ui::row(ga, 8);
            row->align = Align::Start;
            row->margin.t = 6;
            auto& seq = gal[i].seq;
            size_t from = seq.size() > 10 ? seq.size() - 10 : 0;
            for (size_t q = from; q < seq.size(); ++q)
                row->add<Avatar>(44, pic_file(img_name(gal[i].uid, seq[q]), 44), nm, gal[i].uid, 0.5f);
        }
    }

    std::vector<const Json*> fl;
    for (auto& f : w["friends_list"].arr())
        if (f["since"].is_number()) fl.push_back(&f);
    if (!fl.empty()) {
        app.section(box, "Friends since");
        Card* fc = box->add<Card>();
        double oldest = 0;
        for (auto* f : fl) oldest = std::max(oldest, unix_now() - D((*f)["since"]));
        int i = 0;
        for (auto* fp : fl) {
            const Json& f = *fp;
            if (++i > 60) break;
            double since = D(f["since"]);
            double yrs = (unix_now() - since) / (365.25 * 86400);
            std::string sub = "since " + fmt_date(since) +
                              (f["nick"].str().empty() ? "" : "  \xC2\xB7  \xE2\x80\x9C" + f["nick"].str() + "\xE2\x80\x9D");
            std::string id = f["id"].str(), name = f["name"].str();
            Json entry = f;
            rank_row(fc, i, name, sub, fmt_f(yrs, 1) + " years",
                     {{static_cast<float>((unix_now() - since) / std::max(1.0, oldest)), VIVID[(i + 2) % VIVID.size()]}},
                     [this, id, name, entry](Widget* r) { return user_pic(r, id, 36, name, entry); }, i > 1);
        }
    }
}

}
