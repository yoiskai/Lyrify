#include <cstdlib>
#include <algorithm>
#include <cmath>

#include "app/app.h"
#include "app/wrapped_ui.h"
#include "core/app_info.h"
#include "core/format.h"
#include "core/paths.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "platform/win.h"

namespace ly::app {

static void paint_bar(Canvas& c, RectF r, const std::vector<std::pair<double, Color>>& parts) {
    float h = r.h, rad = h / 2;
    c.fill_rrect(r, rad, T().off);
    float x = r.x;
    for (auto& [frac, col] : parts) {
        if (frac <= 0) continue;
        float w = static_cast<float>(r.w * std::min(1.0, frac));
        c.fill_rrect({x, r.y, std::max(h, w), h}, rad, col);
        x += w;
    }
}

static constexpr const char* RISK_TEXT =
    "Changing your status automatically is against Discord's Terms of Service and can get your account banned. "
    "The chance is small, but it's never zero. You use it at your own risk.";

void App::page_now(Box* p) {
    header(p, "now", "Now Playing", "What Spotify is playing right now and what your Discord status shows.");

    Card* hero = p->add<Card>(18, &Theme::card, 16);
    Box* b = ui::row(hero, 20);
    b->cross = Align::Fill;
    art_ = b->add<Painter>(132, 132, [this](Canvas& c, RectF r) {
        if (art_img_) {
            c.image(*art_img_, r, 1.0f, 12);
        } else {
            const Theme& t = T();
            Color a = dark_ ? t.card2 : Color::hex("#e9e9e9"), bb = dark_ ? t.bg : Color::hex("#d4d4d4");
            c.gradient_rrect(r, 12, a, bb, true);
            c.text(glyph::NOTE, F().icon_l, r, t.faint, HAlign::Center, VAlign::Middle);
        }
    });
    art_->click = nullptr;
    art_->align = Align::Start;
    Box* info = col(b);
    info->flex = 1;
    Box* top = ui::row(info, 0);
    eq_ = top->add<Painter>(16, 12, [this](Canvas& c, RectF r) {
        float bw = 3, gap = (16 - 3 * bw) / 2;
        Color col = eq_playing_ ? np_color() : T().faint;
        double now = mono();
        for (int i = 0; i < 3; ++i) {
            double k = (eq_playing_ && anim().enabled) ? 0.3 + 0.7 * std::fabs(std::sin(now * (4.2 + i * 1.3) + i * 1.7))
                                                       : (i == 0 ? 0.35 : i == 1 ? 0.6 : 0.45);
            float h = std::max(2.0f, static_cast<float>(12 * k));
            c.fill_rect({r.x + i * (bw + gap), r.b() - h, bw, h}, col);
        }
    });
    play_lbl_ = label(top, "NOTHING PLAYING", F().tiny, Ink(&Theme::muted));
    play_lbl_->margin.l = 8;
    top->add<Spacer>(0, 0)->flex = 1;
    top->add<IconButton>(glyph::PREV, [this] { media_cmd("prev"); }, Button::Ghost, 34);
    play_btn_ = top->add<IconButton>(glyph::PLAY_M, [this] { media_cmd("toggle"); }, Button::Primary, 40, F().icon);
    play_btn_->margin = Pad(4, 0, 4, 0);
    top->add<IconButton>(glyph::NEXT, [this] { media_cmd("next"); }, Button::Ghost, 34);
    title_lbl_ = label(info, "", F().h2, Ink(&Theme::text), true);
    title_lbl_->margin.t = 8;
    artist_lbl_ = label(info, "", F().body, Ink(&Theme::muted), true);
    artist_lbl_->margin.t = 2;
    info->add<Spacer>(0, 0)->flex = 1;
    bar_ = info->add<Painter>(-1, 6, [this](Canvas& c, RectF r) {
        std::vector<std::pair<double, Color>> parts;
        if (bar_p_ > 0) parts.push_back({bar_p_, np_color()});
        paint_bar(c, r, parts);
    });
    bar_->fixed_w = -1;
    bar_->margin = Pad(0, 14, 0, 6);
    bar_->click = [this](const MouseEv& e) {
        double dur;
        {
            std::lock_guard lk(state.m);
            dur = state.dur;
        }
        if (dur > 0) media_cmd("seek", dur * std::clamp((e.x - bar_->rect.x) / std::max(1.0f, bar_->rect.w), 0.0f, 1.0f));
    };
    Box* times = ui::row(info);
    t_left_ = label(times, "0:00", F().small, Ink(&Theme::muted));
    times->add<Spacer>(0, 0)->flex = 1;
    t_right_ = label(times, "0:00", F().small, Ink(&Theme::muted));

    Card* ly = p->add<Card>(20, &Theme::card, 16);
    ly->margin.t = 14;
    Box* hdr = ui::row(ly);
    eyebrow(hdr, "Lyrics");
    src_lbl_ = label(hdr, "", F().small, Ink(&Theme::faint));
    src_lbl_->margin.l = 10;
    hdr->add<Spacer>(0, 0)->flex = 1;
    hdr->add<IconButton>(glyph::MINUS, [this] { nudge(-100); }, Button::Chip, 30);
    sync_lbl_ = label(hdr, "", F().small, Ink(&Theme::muted));
    sync_lbl_->fixed_w = 64;
    sync_lbl_->halign = HAlign::Center;
    sync_lbl_->on_click = [this] { v_shift.set("0"); };
    hdr->add<IconButton>(glyph::PLUS, [this] { nudge(100); }, Button::Chip, 30);
    auto* div = hdr->add<Separator>(true);
    div->fixed_h = 20;
    div->margin = Pad(10, 0, 10, 0);
    hdr->add<IconButton>(glyph::CENTER, [this] { lyr_view_->recenter(); }, Button::Chip, 30)->margin.r = 6;
    hdr->add<IconButton>(glyph::COPY_L, [this] { copy_lyrics(); }, Button::Chip, 30)->margin.r = 6;
    ov_btn_ = hdr->add<IconButton>(glyph::OVERLAY, [this] { v_overlay.set(!v_overlay.get()); }, Button::Chip, 30);
    lyr_view_ = ly->add<LyricsView>(250, [this](double ms) { seek_ms(ms); });
    lyr_view_->margin.t = 12;
    lyr_view_->marker_color = [this] { return np_color(); };

    Card* dc = p->add<Card>(20, &Theme::card, 16);
    dc->margin.t = 14;
    eyebrow(dc, "Discord status");
    Box* r = ui::row(dc, 14);
    r->cross = Align::Start;
    r->margin.t = 12;
    av_ = r->add<Painter>(50, 50, [this](Canvas& c, RectF rr) {
        const Theme& t = T();
        float av = 46;
        RectF a{rr.x, rr.y, av, av};
        if (av_img_) {
            c.image(*av_img_, a, 1.0f, av / 2);
        } else {
            c.fill_ellipse(a.cx(), a.cy(), av / 2, av / 2, t.card2);
            c.stroke_ellipse(a.cx(), a.cy(), av / 2 - 0.5f, av / 2 - 0.5f, t.line);
            c.text(glyph::PERSON, F().icon, a.moved(0, 1), t.muted, HAlign::Center, VAlign::Middle);
        }
        float dd = 16, cx = rr.x + av - dd / 2 + 2, cy = rr.y + av - dd / 2 + 2;
        c.fill_ellipse(cx, cy, dd / 2, dd / 2, t.card);
        c.fill_ellipse(cx, cy, (dd - 6) / 2, (dd - 6) / 2, GREEN);
    });
    av_->click = nullptr;
    Box* right = col(r);
    right->flex = 1;
    Box* names = ui::row(right, 8);
    dc_name_ = label(names, "You", F().bodyb);
    dc_user_ = label(names, "", F().small, Ink(&Theme::muted));
    Card* bub = right->add<Card>(12, &Theme::card2, 10, false);
    bub->margin.t = 6;
    dc_lbl_ = label(bub, "", F().body, Ink(&Theme::text), true);
    label(right, RISK_TEXT, F().small, Ink(&Theme::faint), true)->margin.t = 10;
}

void App::nudge(int d) { v_shift.set(std::to_string(std::clamp(shift_ms() + d, -3000, 3000))); }

void App::seek_ms(double ms) { media_cmd("seek", std::max(0.0, (ms - shift_ms()) / 1000 + 0.05)); }

void App::copy_lyrics() {
    LyricsPtr lyr;
    std::string title, artist;
    {
        std::lock_guard lk(state.m);
        lyr = state.lyr;
        title = state.title;
        artist = state.artist;
    }
    if (!lyr) {
        toast("No lyrics to copy yet.", glyph::INFO);
        return;
    }
    std::string text;
    for (size_t i = 0; i < lyr->texts.size(); ++i) {
        if (i) text += "\n";
        text += trim(lyr->texts[i]);
    }
    clipboard_set(trim(artist + " \xC2\xB7 " + title + "\n\n" + text));
    toast("Lyrics copied to the clipboard.", glyph::CHECK);
}

void App::render_art(std::shared_ptr<const std::string> data) {
    art_data_ = data;
    gfx::Image::Ptr img;
    if (data && !data->empty()) {
        auto src = gfx::Image::decode(*data, 600);
        if (src) img = src->square()->resized(static_cast<int>(132 * scale() * 1.0f), static_cast<int>(132 * scale()));
        if (img) {
            auto col = src->square()->vibrant();
            if (col && !dark_) col = mix(*col, Color::hex("#000000"), 0.3);
            art_color_ = col;
        }
    }
    if (!img) art_color_.reset();
    art_img_ = img;
    if (art_) art_->invalidate();
}

void App::profile_poll() {
    after(180000, [this] {
        if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_) && !trim(v_dc.get()).empty()) load_profile();
        profile_poll();
    });
}

void App::load_profile() {
    profile_at_ = mono();
    wr->voice_sync_soon();
    std::string token = trim(v_dc.get());
    int ver = ++profile_ver_;
    if (token.empty()) {
        profile_.reset();
        save_profile_cache(std::nullopt);
        render_profile(true);
        return;
    }
    if (std::getenv("YOIZENTRA_OFFLINE")) return;
    std::optional<DiscordProfile> known = profile_;
    bg([this, token, ver, known] {
        std::optional<DiscordProfile> prof;
        try {
            prof = fetch_discord_profile(token, known && known->error.empty() ? &*known : nullptr);
        } catch (...) {
            prof.reset();
        }
        post([this, prof, ver] {
            if (ver != profile_ver_) return;
            if (prof || trim(v_dc.get()).empty()) {
                bool same = prof && profile_ && prof->name == profile_->name && prof->username == profile_->username &&
                            prof->avatar == profile_->avatar && prof->error == profile_->error;
                if (same) return;
                profile_ = prof;
                save_profile_cache(profile_);
            }
            render_profile(true);
        });
    });
}

void App::render_profile(bool force) {
    update_side_profile();
    if (!built("now")) return;
    bool incog = v_incog.get();
    const DiscordProfile* prof = (profile_ && profile_->error.empty()) ? &*profile_ : nullptr;
    std::string key = (prof ? prof->name + "\x01" + prof->username + std::to_string(prof->avatar.size()) : "-") +
                      (incog ? "i" : "") + (dark_ ? "d" : "l");
    if (key == profile_shown_ && !force) return;
    profile_shown_ = key;
    if (prof) {
        std::string name = prof->name.empty() ? "You" : prof->name, user = prof->username;
        if (incog) {
            name = std::string(std::max<size_t>(3, u8len(name)), '*');
            user = std::string(std::max<size_t>(3, u8len(user)), '*');
        }
        dc_name_->set_text(name);
        dc_user_->set_text(user.empty() ? "" : "@" + user);
    } else {
        dc_name_->set_text("You");
        dc_user_->set_text("");
    }
    av_img_.reset();
    if (prof && !incog && !prof->avatar.empty()) {
        auto img = gfx::Image::decode(prof->avatar, 256);
        if (img) av_img_ = img->square()->resized(static_cast<int>(46 * scale()), static_cast<int>(46 * scale()));
    }
    if (av_) av_->invalidate();
}

void App::page_stats(Box* p) {
    Box* h = ui::row(p, 16);
    h->cross = Align::Start;
    h->margin.b = 20;
    Box* left = col(h);
    left->flex = 1;
    label(left, "Stats", F().h1);
    label(left, "Everything Yoizentra has put in your status so far.", F().body,
          Ink(&Theme::muted), true)
        ->margin.t = 2;
    auto* seg = h->add<Segmented>(&v_stats_view,
                                  std::vector<std::pair<std::string, std::string>>{{"original", "Original"},
                                                                                   {"compact", "Compact"}});
    seg->margin.t = 4;
    stats_content_ = col(p);
    fill_stats(stats_content_);
}

void App::fill_stats(Box* box) {
    stat_lbls_.clear();
    top_rows_.clear();
    src_bar_ = nullptr;
    src_legend_ = nullptr;
    if (v_stats_view.get() == "compact") stats_compact(box);
    else stats_original(box);
    stats_next_ = 0;
}

static const std::vector<std::pair<std::string, std::string>> STAT_TILES = {
    {"lines_shown", "Lyric lines shown"}, {"share_seconds", "Time sharing"},
    {"music_seconds", "Music time while sharing"}, {"words", "Words sung"},
    {"songs_played", "Songs played"}, {"unique", "Different songs"},
    {"updates", "Status updates"}, {"sessions", "Sessions"},
    {"longest_session", "Longest session"}, {"found_rate", "Lyrics found"},
    {"chars", "Characters sent"}, {"per_hour", "Lines per hour"},
};

void App::stats_compact(Box* p) {
    const int cols = 3;
    Box* r = nullptr;
    for (size_t i = 0; i < STAT_TILES.size(); ++i) {
        if (i % cols == 0) {
            r = ui::row(p, 12);
            r->cross = Align::Fill;
            r->margin.b = 12;
        }
        Card* c = r->add<Card>(16, &Theme::card, 14);
        c->flex = 1;
        auto* v = label(c, "0", F().h1, Ink(&Theme::accent));
        label(c, STAT_TILES[i].second, F().small, Ink(&Theme::muted));
        auto* sub = label(c, "", F().small, Ink(&Theme::faint));
        stat_lbls_[STAT_TILES[i].first] = {v, sub};
    }
    Box* tops = ui::row(p, 12);
    tops->cross = Align::Fill;
    tops->margin.t = 2;
    for (auto [key, title] : {std::pair<const char*, const char*>{"artists", "Top artists"}, {"tracks", "Top songs"}}) {
        Card* c = tops->add<Card>(18, &Theme::card, 14);
        c->flex = 1;
        eyebrow(c, title)->margin.b = 8;
        std::vector<TopRow> rows;
        for (int i = 0; i < 5; ++i) {
            Box* rr = ui::row(c, 0);
            rr->margin = Pad(0, 2, 0, 2);
            auto* n = label(rr, std::to_string(i + 1), F().bodyb, Ink(&Theme::faint));
            n->fixed_w = 22;
            auto* name = label(rr, "", F().body);
            name->flex = 1;
            auto* cnt = label(rr, "", F().small, Ink(&Theme::muted));
            rows.push_back({name, cnt, nullptr});
        }
        top_rows_[key] = rows;
    }
    Card* last = p->add<Card>(18, &Theme::card, 14);
    last->margin.t = 12;
    eyebrow(last, "Last line shown");
    last_line_lbl_ = label(last, "", F().lyric, Ink(&Theme::text), true);
    last_line_lbl_->margin.t = 6;
    stats_footer(p);
}

void App::stats_footer(Box* p) {
    Box* foot = ui::row(p);
    foot->margin = Pad(0, 16, 0, 4);
    label(foot, "Stats are saved automatically.", F().small, Ink(&Theme::faint));
    foot->add<Spacer>(0, 0)->flex = 1;
    reset_armed_ = false;
    reset_btn_ = foot->add<Button>("Reset stats", [this] { reset_stats(); }, Button::Secondary, nullptr, 36, 170);
}

static void metric_row(App& app, Box* parent, const std::vector<std::pair<std::string, std::string>>& items,
                       std::map<std::string, std::pair<Label*, Label*>>& out) {
    Box* r = ui::row(parent);
    r->cross = Align::Fill;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i) {
            auto* s = r->add<Separator>(true);
            s->margin = Pad(14, 0, 14, 0);
        }
        Box* f = col(r);
        f->flex = 1;
        auto* v = app.label(f, "0", F().stat);
        app.label(f, items[i].second, F().small, Ink(&Theme::muted));
        auto* sub = app.label(f, "", F().small, Ink(&Theme::faint));
        out[items[i].first] = {v, sub};
    }
}

void App::stats_original(Box* p) {
    std::map<std::string, std::pair<Label*, Label*>> m;
    Card* hero = p->add<Card>(24, &Theme::card, 18);
    Box* hb = ui::row(hero);
    hb->cross = Align::Start;
    Box* left = col(hb);
    left->flex = 1;
    eyebrow(left, "Lyric lines shown");
    auto* big = label(left, "0", F().hero, Ink(&Theme::accent));
    big->margin.t = 2;
    auto* fun = label(left, "", F().small, Ink(&Theme::muted));
    stat_lbls_["lines_shown"] = {big, fun};
    Box* right = col(hb);
    for (auto [key, lbl] : {std::pair<const char*, const char*>{"share_seconds", "time sharing"},
                            {"songs_played", "songs played"},
                            {"unique", "different songs"}}) {
        Box* r = ui::row(right, 8);
        r->align = Align::End;
        r->margin = Pad(0, 3, 0, 3);
        auto* v = label(r, "0", F().h2);
        label(r, lbl, F().small, Ink(&Theme::muted));
        stat_lbls_[key] = {v, nullptr};
    }

    section(p, "Lyrics");
    Card* c = p->add<Card>(20, &Theme::card, 16);
    metric_row(*this, c, {{"words", "Words sung"}, {"chars", "Characters sent"}, {"per_hour", "Lines per hour"},
                          {"updates", "Status updates"}}, m);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    eyebrow(c, "Last line shown");
    last_line_lbl_ = label(c, "", F().lyric, Ink(&Theme::text), true);
    last_line_lbl_->margin.t = 6;

    section(p, "Listening");
    c = p->add<Card>(20, &Theme::card, 16);
    metric_row(*this, c, {{"music_seconds", "Music time while sharing"}, {"artists_n", "Artists"},
                          {"found_rate", "Songs with synced lyrics"}}, m);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    Box* src = ui::row(c);
    eyebrow(src, "Lyrics sources");
    src->add<Spacer>(0, 0)->flex = 1;
    src_legend_ = label(src, "", F().small, Ink(&Theme::muted));
    src_bar_ = c->add<Painter>(-1, 8, [this](Canvas& cc, RectF r) { paint_bar(cc, r, src_parts_); });
    src_bar_->margin.t = 10;

    section(p, "Sessions");
    c = p->add<Card>(20, &Theme::card, 16);
    metric_row(*this, c, {{"sessions", "Sessions"}, {"longest_session", "Longest session"},
                          {"avg_session", "Average session"}, {"first_used", "Counting since"}}, m);

    section(p, "Favorites");
    Box* tops = ui::row(p, 14);
    tops->cross = Align::Fill;
    for (auto [key, title] : {std::pair<const char*, const char*>{"artists", "Top artists"}, {"tracks", "Top songs"}}) {
        Card* cc = tops->add<Card>(18, &Theme::card, 16);
        cc->flex = 1;
        eyebrow(cc, title)->margin.b = 6;
        std::vector<TopRow> rows;
        for (int i = 0; i < 5; ++i) {
            Box* r = col(cc);
            r->margin.t = 6;
            Box* top = ui::row(r);
            auto* n = label(top, std::to_string(i + 1), F().bodyb, i == 0 ? Ink(&Theme::accent) : Ink(&Theme::faint));
            n->fixed_w = 22;
            auto* name = label(top, "", F().body);
            name->flex = 1;
            auto* cnt = label(top, "", F().small, Ink(&Theme::muted));
            TopRow tr{name, cnt, nullptr, 0, i == 0};
            rows.push_back(tr);
        }
        top_rows_[key] = rows;
        auto& vec = top_rows_[key];
        for (int i = 0; i < 5; ++i) {
            Box* r = static_cast<Box*>(vec[i].name->parent()->parent());
            std::string k = key;
            vec[i].bar = r->add<Painter>(-1, 4, [this, k, i](Canvas& c2, RectF rr) {
                auto it = top_rows_.find(k);
                if (it == top_rows_.end() || i >= static_cast<int>(it->second.size())) return;
                const TopRow& t = it->second[i];
                std::vector<std::pair<double, Color>> parts;
                if (t.frac > 0) parts.push_back({t.frac, t.first ? T().accent : mix(T().accent, T().card, 0.45)});
                paint_bar(c2, rr, parts);
            });
            vec[i].bar->margin = Pad(22, 4, 0, 0);
        }
    }
    for (auto& [k, v] : m) stat_lbls_[k] = {v.first, v.second};
    stats_footer(p);
}

void App::reset_stats() {
    if (!reset_armed_) {
        reset_armed_ = true;
        reset_btn_->update_look("Click again to reset", Button::Danger);
        Button* b = reset_btn_;
        after(3000, [this, b] {
            if (reset_armed_ && reset_btn_ == b) {
                reset_armed_ = false;
                reset_btn_->update_look("Reset stats", Button::Secondary);
            }
        });
        return;
    }
    reset_armed_ = false;
    reset_btn_->update_look("Reset stats", Button::Secondary);
    stats.reset();
    stats_next_ = 0;
    toast("Stats reset.", glyph::CHECK);
}

void App::update_stats_view() {
    Json d = stats.snapshot();
    double found = d.get_num("lyrics_found"), missing = d.get_num("lyrics_missing");
    double share = d.get_num("share_seconds"), hours = share / 3600;
    int64_t words = d.get_int("words"), lines = d.get_int("lines_shown"), sessions = d.get_int("sessions");
    double pages = words / 250.0;
    std::string fun = words ? "\xE2\x89\x88 " + commas_f(pages, 1) + " book pages of lyrics" : "Start sharing to fill these up.";
    char buf[64];
    std::map<std::string, std::pair<std::string, std::optional<std::string>>> vals;
    vals["lines_shown"] = {commas(lines), fun};
    vals["share_seconds"] = {fmt_duration(share), std::nullopt};
    vals["songs_played"] = {commas(d.get_int("songs_played")), std::nullopt};
    vals["unique"] = {commas(static_cast<int64_t>(d["tracks"].size())), std::nullopt};
    std::snprintf(buf, sizeof buf, "~%.1f per line", words / static_cast<double>(std::max<int64_t>(1, lines)));
    vals["words"] = {commas(words), words ? std::string(buf) : ""};
    vals["chars"] = {commas(d.get_int("chars")), ""};
    vals["per_hour"] = {hours >= 0.05 ? commas_f(lines / hours, 0) : "0", ""};
    vals["updates"] = {commas(d.get_int("updates")), ""};
    double music = d.get_num("music_seconds");
    vals["music_seconds"] = {fmt_duration(music),
                             share >= 60 ? std::to_string(static_cast<int64_t>(std::nearbyint(100 * music / share))) +
                                               "% of sharing time"
                                         : ""};
    vals["artists_n"] = {commas(static_cast<int64_t>(d["artists"].size())), ""};
    if (found + missing > 0)
        vals["found_rate"] = {std::to_string(static_cast<int64_t>(std::nearbyint(100 * found / (found + missing)))) + "%",
                              commas(static_cast<int64_t>(found)) + " of " + commas(static_cast<int64_t>(found + missing)) + " songs"};
    else vals["found_rate"] = {"0%", ""};
    vals["sessions"] = {commas(sessions), ""};
    vals["longest_session"] = {fmt_duration(d.get_num("longest_session")), ""};
    vals["avg_session"] = {sessions ? fmt_duration(share / sessions) : "0s", ""};
    std::string first = d.get_str("first_used");
    vals["first_used"] = {first.empty() ? "Not yet" : first, ""};
    bool compact = src_bar_ == nullptr;
    auto sorted = [&](const Json& o) {
        std::vector<std::pair<std::string, int64_t>> v;
        for (auto& [k, n] : o.items()) v.push_back({k, n.as_int()});
        std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
        return v;
    };
    if (compact) {
        vals["lines_shown"].second = "";
        std::vector<std::pair<std::string, int64_t>> srcs;
        for (auto& [k, n] : d["sources"].items()) srcs.push_back({k, n.as_int()});
        std::sort(srcs.begin(), srcs.end());
        std::string s;
        for (auto& [k, n] : srcs) s += (s.empty() ? "" : "  \xC2\xB7  ") + k + " " + commas(n);
        vals["found_rate"].second = s;
        vals["unique"].second = d["artists"].size() ? "by " + commas(static_cast<int64_t>(d["artists"].size())) + " artists" : "";
        vals["share_seconds"].second = "";
        vals["songs_played"].second = "";
    }
    for (auto& [key, v] : vals) {
        auto it = stat_lbls_.find(key);
        if (it == stat_lbls_.end()) continue;
        it->second.v->set_text(v.first);
        if (it->second.sub && v.second) it->second.sub->set_text(*v.second);
    }
    if (!compact) {
        auto srcs = sorted(d["sources"]);
        double total = 0;
        for (auto& [k, n] : srcs) total += n;
        src_parts_.clear();
        std::string legend;
        for (auto& [k, n] : srcs) {
            Color col = k == "Spotify" ? Color::hex("#1db954") : k == "LRCLIB" ? T().accent : T().muted;
            if (total > 0) src_parts_.push_back({n / total, col});
            legend += (legend.empty() ? "" : "   ") + k + "  " + commas(n);
        }
        src_legend_->set_text(srcs.empty() ? "No lyrics yet" : legend);
        src_bar_->invalidate();
    }
    for (auto& [key, rows] : top_rows_) {
        auto top = sorted(d[key]);
        if (top.size() > 5) top.resize(5);
        double most = top.empty() ? 1 : std::max<int64_t>(1, top[0].second);
        for (size_t i = 0; i < rows.size(); ++i) {
            if (i < top.size()) {
                auto& [nm0, n] = top[i];
                std::string nm = nm0;
                for (size_t at; (at = nm.find(" \xE2\x80\x93 ")) != std::string::npos;) nm.replace(at, 5, " \xC2\xB7 ");
                rows[i].name->set_text(u8len(nm) <= 44 ? nm : u8_head(nm, 43) + "\xE2\x80\xA6");
                rows[i].cnt->set_text(commas(n) + " play" + (n != 1 ? "s" : ""));
                rows[i].frac = static_cast<float>(n / most);
            } else {
                rows[i].name->set_text(i == 0 ? "Nothing yet" : "");
                rows[i].cnt->set_text("");
                rows[i].frac = 0;
            }
            if (rows[i].bar) rows[i].bar->invalidate();
        }
    }
    std::string ll = d.get_str("last_line");
    last_line_lbl_->set_text(ll.empty() ? "Nothing yet. Start sharing!" : ll);
}

void App::field_block(Box* parent, const std::string& title, const std::string& desc, StrVar* var) {
    label(parent, title, F().bodyb);
    if (!desc.empty()) label(parent, desc, F().small, Ink(&Theme::muted), true)->margin.t = 2;
    auto* f = parent->add<Field>(var, true);
    f->fixed_w = -1;
    f->margin.t = 10;
}

void App::page_accounts(Box* p) {
    header(p, "accounts", "Accounts", "Your Discord and Spotify.");
    Card* lg = p->add<Card>();
    lg->margin.b = 14;
    Box* lr = ui::row(lg, 16);
    lr->cross = Align::Center;
    Box* lt = col(lr);
    lt->flex = 1;
    label(lt, "Discord account", F().bodyb);
    label(lt, "Sign in on Discord's own page.", F().small, Ink(&Theme::muted), true)->margin.t = 2;
    lr->add<Button>("Log in with Discord", [this] { discord_login(); }, Button::Primary, "\xEE\xA3\x97", 38, -1,
                    std::nullopt, 12);
    Card* sg = p->add<Card>();
    sg->margin.b = 14;
    Box* sr = ui::row(sg, 16);
    sr->cross = Align::Center;
    Box* st = col(sr);
    st->flex = 1;
    label(st, "Spotify account", F().bodyb);
    label(st, "Optional. Spotify Premium: smooth status. Spotify Free: the status is sometimes late or too early.", F().small, Ink(&Theme::muted), true)->margin.t = 2;
    sr->add<Button>("Log in with Spotify", [this] { spotify_login(); }, Button::Primary, "\xEE\xA3\x97", 38, -1,
                    std::nullopt, 12);
    Card* c = p->add<Card>();
    field_block(c, "Discord token", "Or paste it here.", &v_dc);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    field_block(c, "Spotify sp_dc", "Or paste it here.", &v_sp);
}

void App::page_status(Box* p) {
    header(p, "status", "Status", "Choose how lyrics appear in your Discord custom status.");
    Card* risk = p->add<Card>();
    risk->margin.b = 14;
    Box* rr = ui::row(risk, 14);
    rr->cross = Align::Start;
    label(rr, glyph::WARN, F().icon, Ink(AMBER))->margin.t = 2;
    Box* rt = col(rr);
    rt->flex = 1;
    label(rt, "Use at your own risk", F().bodyb);
    label(rt, RISK_TEXT, F().small, Ink(&Theme::muted), true)->margin.t = 2;
    Card* c = p->add<Card>();
    label(c, "Emoji", F().bodyb);
    label(c,
          "Shown before the lyrics. Leave empty for none.",
          F().small, Ink(&Theme::muted), true)
        ->margin.t = 2;
    Box* r = ui::row(c, 12);
    r->margin.t = 12;
    r->add<Field>(&v_emoji, false, 150, HAlign::Left, F().emoji);
    Box* chips = ui::row(r, 6);
    for (const char* e : {"\xF0\x9F\x8E\xB5", "\xF0\x9F\x8E\xB6", "\xF0\x9F\x8E\xA7", "\xF0\x9F\x8E\xA4",
                          "\xF0\x9F\x94\xA5", "\xE2\x9C\xA8", "\xF0\x9F\x96\xA4"}) {
        std::string em = e;
        chips->add<Button>(em, [this, em] { v_emoji.set(em); }, Button::Chip, nullptr, 34, 40, F().emoji);
    }
    chips->add<Button>("None", [this] { v_emoji.set(""); }, Button::Chip, nullptr, 34);

    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    Box* hdr = ui::row(c, 16);
    hdr->cross = Align::Start;
    Box* lt = col(hdr);
    lt->flex = 1;
    label(lt, "Server emoji", F().bodyb);
    label(lt,
          "Pick a server, then an emoji. Needs Nitro.",
          F().small, Ink(&Theme::muted), true)
        ->margin.t = 2;
    srv_btn_ = hdr->add<Button>(guilds_.empty() ? "Load my servers" : "Refresh servers", [this] { load_guilds(); },
                                Button::Secondary);
    srv_hint_ = label(c, "", F().small, Ink(&Theme::faint));
    srv_hint_->margin.t = 10;
    Box* box = ui::row(c, 16);
    box->cross = Align::Start;
    box->margin.t = 6;
    Box* colm = col(box);
    colm->fixed_w = 262;
    auto* search = colm->add<Field>(&v_srv_search, false, 262);
    search->placeholder = "Search servers\xE2\x80\xA6";
    static bool watched = false;
    if (!watched) {
        watched = true;
        v_srv_search.watch_forever([this] { refresh_guilds(true); });
    }
    Card* left = colm->add<Card>(6, &Theme::field, 12);
    left->margin.t = 8;
    guild_list_ = left->add<ServerList>(250, [this](const GridItem& it) { pick_guild(it); });
    Box* right = col(box);
    right->flex = 1;
    emo_title_ = label(right, "", F().tiny, Ink(&Theme::muted));
    emo_title_->margin.t = 4;
    emoji_grid_ = right->add<IconGrid>(42, [this](const GridItem& it) { pick_emoji(it); },
                                       [this](const GridItem* it) { hover_emoji(it); }, false, 258);
    emoji_grid_->margin.t = 6;
    refresh_guilds();
    refresh_emojis();
    after(1500, [this] { start_scan(false); });

    Card* c2 = p->add<Card>();
    c2->margin.t = 14;
    row(c2, "Lines in status", "How many lines are shown at once.",
        std::make_unique<Stepper>(&v_lines, 1, 8, 1), false);
    row(c2, "Display mode", "Rolling follows the song, Blocks shows groups of lines.",
        std::make_unique<Segmented>(&v_mode, std::vector<std::pair<std::string, std::string>>{{"rolling", "Rolling"},
                                                                                             {"blocks", "Blocks"}}));
    row(c2, "Minimum interval", "Seconds between status updates.",
        std::make_unique<Stepper>(&v_interval, 1, 60, 1));
    row(c2, "Timing shift",
        "Milliseconds. Positive shows lines earlier.",
        std::make_unique<Stepper>(&v_shift, -3000, 3000, 50));
}

void App::page_lyrics(Box* p) {
    header(p, "lyrics", "Lyrics", "Fine-tune which lines make it into your status.");
    Card* c = p->add<Card>();
    row(c, "Clear status when paused", "Removes your status a few seconds after you pause.",
        std::make_unique<Toggle>(&v_pause), false);
    row(c, "Show the song name when there are no lyrics", "Artist and title instead.",
        std::make_unique<Toggle>(&v_fallback));
    row(c, "Hide text in brackets", "Drops ad-libs like (yeah) and [Chorus].",
        std::make_unique<Toggle>(&v_brackets));
    row(c, "Hide text in quotes", "Removes quoted fragments from lines.", std::make_unique<Toggle>(&v_quotes));
    section(p, "Sources");
    Card* c2 = p->add<Card>();
    row(c2, "Where lyrics come from",
        "Spotify first, LRCLIB when a song isn't there.",
        std::make_unique<Segmented>(&v_src, std::vector<std::pair<std::string, std::string>>{
                                                {"auto", "Spotify first"}, {"lrclib", "LRCLIB only"}}),
        false);
    c2->add<Separator>()->margin = Pad(0, 14, 0, 14);
    Box* r = ui::row(c2, 8);
    r->cross = Align::Start;
    src_dot_ = label(r, "\xE2\x97\x8F", F().body, Ink(&Theme::faint));
    src_status_ = label(r, "", F().small, Ink(&Theme::text), true);
    src_status_->flex = 1;
    auto* chk = r->add<Button>("Check Spotify", [this] { check_spotify(); }, Button::Secondary, glyph::REFRESH, 32);
    chk->margin.l = 6;
    src_key_.clear();
    update_src_status();
}

void App::check_spotify() {
    if (trim(v_sp.get()).empty()) {
        toast("Log in with Spotify first (click Yoizentra, top left).", glyph::INFO);
        show_page_in("settings", "accounts");
        return;
    }
    save_now();
    toast("Checking your Spotify account\xE2\x80\xA6", glyph::INFO, 2000);
    run_detached([this] { finder.check(true); });
}

void App::update_src_status() {
    finder.refresh();
    std::string st = finder.state();
    auto prem = finder.premium();
    std::string key = std::to_string(finder.ver()) + st + (prem ? (*prem ? "1" : "0") : "-") + v_src.get();
    if (key == src_key_) return;
    src_key_ = key;
    Ink col(&Theme::faint);
    std::string text;
    if (v_src.get() == "lrclib") {
        text = "LRCLIB only.";
    } else if (st == "off") {
        col = Ink(AMBER);
        text = "Not connected to Spotify. Using LRCLIB.";
    } else if (st == "expired") {
        col = Ink(DANGER);
        text = "Spotify session expired. Log in again in Accounts. Using LRCLIB.";
    } else if (st == "outdated") {
        col = Ink(AMBER);
        text = "Spotify changed its login. Yoizentra needs an update. Using LRCLIB.";
    } else if (st == "blocked") {
        col = Ink(AMBER);
        text = "Spotify Free: using LRCLIB, so the status is sometimes late or too early. Premium makes it smooth.";
    } else if (st == "checking" && !prem) {
        col = Ink(&Theme::muted);
        text = "Checking your Spotify account\xE2\x80\xA6";
    } else if (prem && !*prem) {
        col = Ink(GREEN);
        text = "Connected \xC2\xB7 Spotify Free. The status is sometimes late or too early. Premium makes it smooth.";
    } else if (prem && *prem) {
        col = Ink(GREEN);
        text = "Connected \xC2\xB7 Spotify Premium.";
    } else {
        col = Ink(GREEN);
        text = "Connected.";
    }
    src_dot_->color = col;
    src_dot_->invalidate();
    src_status_->set_text(text);
}

void App::page_look(Box* p) {
    header(p, "look", "Appearance", "Make it yours.");
    Card* c = p->add<Card>();
    row(c, "Theme", "Dark, light, or follow Windows.",
        std::make_unique<Segmented>(&v_theme, std::vector<std::pair<std::string, std::string>>{
                                                  {"dark", "Dark"}, {"light", "Light"}, {"system", "System"}}),
        false);
    auto sw = std::make_unique<Swatches>(accent_name, [this](const std::string& name) {
        accent_name = name;
        on_setting(false);
        retheme();
    });
    Swatches* swp = sw.get();
    sw->on_custom = [this, swp](RectF dot) {
        std::string start = is_custom_accent(accent_name) ? accent_name : "#8b5cf6";
        pick_color(dot, start, [this, swp](const std::string& h) {
            std::string name = h.empty() ? "mono" : h;
            accent_name = name;
            swp->current = name;
            on_setting(false);
            retheme();
        });
    };
    row(c, "Accent color", "Mono keeps it all gray. The last one is any color.", std::move(sw));
    {
        auto cd = std::make_unique<ColorDots>(&v_card_color, std::vector<std::string>{"#1c1c1c", "#1b2537", "#141c3a", "#261a3d",
                                                                                      "#122a1f", "#3a1820", "#33261a"});
        cd->on_custom = [this](RectF dot) {
            std::string start = v_card_color.get().empty() ? "#1c1c1c" : v_card_color.get();
            std::string before = v_card_color.get();
            pick_color(dot, start, [this, before, start](const std::string& h) { v_card_color.set(h == start ? before : h); });
        };
        row(c, "Card color", "The boxes on every page. Only a tint, so the text stays easy to read.", std::move(cd));
    }
    row(c, "Card opacity", "0 % blends the cards into the panel behind them, so they match it.",
        std::make_unique<Slider>(&v_card_opacity, 0, 100, "%"));
    row(c, "Animations", "Smooth motion everywhere.", std::make_unique<Toggle>(&v_anim));
    section(p, "Window");
    Card* w = p->add<Card>();
    auto dots = std::make_unique<ColorDots>(&v_bg, std::vector<std::string>{"#1e1d1c", "#09090b", "#1b2537", "#141c3a",
                                                                             "#261a3d", "#122a1f", "#3a1820", "#33261a"});
    dots->on_custom = [this](RectF dot) {
        std::string start = v_bg.get().empty() ? "#1e1d1c" : v_bg.get();
        std::string before = v_bg.get();
        pick_color(dot, start, [this, before, start](const std::string& h) { v_bg.set(h == start ? before : h); });
    };
    ColorDots* dp = dots.get();
    row(w, "Background color", "", std::move(dots), false);
    if (const char* pk = std::getenv("YOIZENTRA_PICKER")) {
        std::string which = pk;
        after(900, [this, which, swp, dp] {
            if (which == "accent") swp->on_custom({swp->rect.r() - 30, swp->rect.y, 30, 30});
            else dp->on_custom({dp->rect.r() - 30, dp->rect.y, 30, 30});
        });
    }
    row(w, "See-through window", "Your desktop shows through.", std::make_unique<Toggle>(&v_glass));
    row(w, "Opacity", "How solid the background is.", std::make_unique<Slider>(&v_opacity, 20, 100, "%"));
    row(w, "Blur", "Blurs what's behind the window.", std::make_unique<Toggle>(&v_blur));
    section(p, "Desktop lyrics");
    Card* d = p->add<Card>();
    row(d, "Show desktop lyrics",
        "The current line floats over every window. Ctrl+L.",
        std::make_unique<Toggle>(&v_overlay), false);
    row(d, "Text size", "In points.",
        std::make_unique<Stepper>(&v_ov_size, 12, 64, 2));
    row(d, "Show the next line", "A smaller preview under it.",
        std::make_unique<Toggle>(&v_ov_next));
}

void App::page_general(Box* p) {
    header(p, "general", "General", "How the app behaves in the background.");
    Card* c = p->add<Card>();
    row(c, "Close to tray", "Closing keeps Yoizentra running in the tray.",
        std::make_unique<Toggle>(&v_tray, tray_ != nullptr), false);
    row(c, "Start with Windows", "Opens quietly in the tray.", std::make_unique<Toggle>(&v_boot));
    row(c, "Start sharing on launch", "Starts right after the app opens.",
        std::make_unique<Toggle>(&v_auto));
    row(c, "Incognito",
        "Hides your name and picture inside the app.",
        std::make_unique<Toggle>(&v_incog));
    section(p, "Menu");
    menu_editor(p->add<Card>());
    section(p, "Intro");
    Card* in = p->add<Card>();
    {
        auto ib = std::make_unique<Box>(Box::Row, 10);
        ib->cross = Align::Center;
        ib->add<Button>("Play", [this] { after(1, [this] { play_intro(); }); }, Button::Ghost, glyph::PLAY, 30);
        ib->add<Toggle>(&v_intro);
        row(in, "Intro when Yoizentra opens", "A short tour of what's inside. Click to skip it.", std::move(ib), false);
    }
    row(in, "Intro sound", "Music under the intro.", std::make_unique<Toggle>(&v_intro_snd));
    rpc_section(p);
    section(p, "Updates");
    Card* up = p->add<Card>();
    row(up, std::string("Yoizentra ") + APP_VERSION, "New versions are required. Yoizentra looks for them by itself, or check now.",
        std::make_unique<Button>("Check for updates", [this] { post([this] { check_update(true); }); }, Button::Secondary,
                                 glyph::REFRESH, 32),
        false);
    section(p, "About");
    Card* a = p->add<Card>();
    Box* r = ui::row(a, 14);
    auto* lg = r->add<Painter>(44, 44, [this](Canvas& cc, RectF rr) {
        if (auto img = logo(static_cast<int>(44 * scale()), true)) cc.image(*img, rr);
    });
    lg->click = nullptr;
    Box* txt = col(r);
    txt->flex = 1;
    label(txt, std::string("Yoizentra  ") + APP_VERSION, F().bodyb);
    label(txt, "Synced lyrics from Spotify in your Discord status.", F().small, Ink(&Theme::muted));
    Box* credit = ui::row(txt, 4);
    credit->margin.t = 4;
    label(credit, "Made by", F().small, Ink(&Theme::faint));
    label(credit, "yoiskai", F().bodyb, Ink(&Theme::accent));
    label(credit, "@r1maciek", F().small, Ink(&Theme::muted))->margin.l = 2;
    r->add<Button>("Open config folder", [] { platform::open_folder(config_path().parent_path().wstring()); },
                   Button::Secondary, glyph::FOLDER);
}

}
