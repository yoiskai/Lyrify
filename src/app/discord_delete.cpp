#include <algorithm>
#include <cstdlib>

#include "app/wrapped_parts.h"
#include "app/wrapped_ui.h"
#include "core/format.h"
#include "core/paths.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "platform/win.h"
#include "wrapped/wiper.h"

namespace ly::app {

using namespace wrapped;

namespace {

constexpr size_t FEED_SHOWN = 5;
constexpr size_t FEED_MAX = FEED_SHOWN + 1;
constexpr float FEED_ROW = 40;
constexpr size_t HIST_SHOWN = 5;

std::string about(double secs) {
    if (secs < 60) return "under a minute";
    int64_t m = static_cast<int64_t>(secs / 60.0 + 0.5);
    if (m < 10) return "about " + std::to_string(m) + " min";
    if (m < 60) return "about " + std::to_string((m + 2) / 5 * 5) + " min";
    int64_t r = (m + 5) / 10 * 10;
    std::string o = "about " + std::to_string(r / 60) + " h";
    if (r % 60) o += " " + std::to_string(r % 60) + " min";
    return o;
}

std::string when(double ts) { return ts > 0 ? local_time_str("%d %b %Y, %H:%M", ts) : ""; }

std::string digits_of(const std::string& raw) {
    std::string id;
    for (char c : raw)
        if (c >= '0' && c <= '9') id += c;
        else if (c == '/') id.clear();
    return id;
}

fs::path export_dir() { return downloads_folder(L" Discord"); }

std::string file_safe(const std::string& s) {
    std::string o;
    for (char c : s) {
        unsigned char u = static_cast<unsigned char>(c);
        bool bad = u < 32 || std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos;
        o += bad ? '_' : c;
    }
    o = trim(o);
    return o.empty() ? "chat" : u8_head(o, 60);
}

fs::path export_run(const Json& r) {
    std::string kind = r["kind"].str(), chat = r["chat"].str();
    std::string title = kind == "dm" ? "DMs with " + chat : chat;
    std::string only = wipe_what_label(r["what"].str());
    std::string t = "Deleted messages\r\n";
    t += title + "\r\n";
    t += "Chat ID: " + r["id"].str() + "\r\n";
    t += "When: " + when(r["at"].as_num()) + "\r\n";
    if (!only.empty()) t += "Only: " + only + "\r\n";
    t += "Deleted: " + commas(r["deleted"].as_int());
    if (r["failed"].as_int()) t += "  \xC2\xB7  kept: " + commas(r["failed"].as_int());
    if (r["secs"].as_num() >= 1) t += "  \xC2\xB7  took " + fmt_duration(r["secs"].as_num());
    std::string stt = r["status"].str();
    if (stt == "stopped") t += "  \xC2\xB7  stopped";
    else if (stt == "error") t += "  \xC2\xB7  didn't finish";
    t += "\r\n\r\n";
    for (auto& it : r["items"].arr()) {
        t += "[" + when(it["ts"].as_num()) + "]  " + it["t"].str();
        if (it.contains("err")) t += "   (kept: " + it["err"].str() + ")";
        t += "\r\n";
    }
    int64_t listed = static_cast<int64_t>(r["items"].size());
    int64_t all = r["deleted"].as_int() + r["failed"].as_int();
    if (all > listed) t += "\r\nand " + commas(all - listed) + " more (only the first " + commas(listed) + " are kept)\r\n";
    fs::path dir = export_dir();
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::string day = local_time_str("%Y-%m-%d %H-%M", r["at"].as_num());
    fs::path f = dir / widen("Deleted " + file_safe(title) + " " + day + ".txt");
    std::string bytes = "\xEF\xBB\xBF" + t;
    return write_file(f, bytes) ? f : fs::path();
}

}

bool WrappedUi::wipe_running() const { return d->wipe && d->wipe->alive(); }

std::pair<std::string, std::string> WrappedUi::rpc_status() const {
    if (wipe_running()) {
        std::string what = wipe_what_label(app.v_dc_what.get());
        std::string head = what.empty() ? "Deleting messages" : "Deleting " + what;
        if (d->wipe_total > 0) return {head, commas(d->wipe_del) + " of " + commas(d->wipe_total) + " deleted"};
        return {head, d->wipe_del ? commas(d->wipe_del) + " deleted" : "Getting started"};
    }
    if (d->running()) return {"Making Discord Wrapped", d->ex_msgs ? commas(d->ex_msgs) + " messages read" : "Reading chats"};
    if (d->who_running()) return {"Looking someone up", "Reading their messages"};
    if (d->save_busy) return {"Saving a profile", "Avatar and banner"};
    return {};
}

void WrappedUi::page_delete(Box* p) {
    app.header(p, "wr_delete", "Delete messages", "Your own messages in one chat, removed one by one at a safe pace.");
    if (d->wipe_hist.is_null()) d->wipe_hist = load_wipe_history();
    if (std::getenv("YOIZENTRA_WIPE_DEMO") && !wipe_running() && d->wipe_feed.empty()) {
        d->wipe_chat = "Alex";
        d->wipe_label = "Deleting\xE2\x80\xA6";
        d->wipe_live = true;
        d->wipe_demo = true;
        d->wipe_open.insert(0);
        d->wipe_del = 412;
        d->wipe_fail = 1;
        d->wipe_total = 1280;
        d->wipe_rate = 48;
        d->wipe_eta = 1080;
        const char* t[] = {"haha no way", "ok see you at 8", "[IMG_2041.png]", "who's on tonight?", "gg",
                           "i'll send it later", "lmaooo", "wait what"};
        double now = unix_now();
        if (std::string(std::getenv("YOIZENTRA_WIPE_DEMO")) == "pick") {
            d->pick_open = true;
            d->pick_items = {{"1", "Alex", "@alex  \xC2\xB7  last message 13 Dec 2026", "11"},
                             {"2", "Weekend squad", "Group  \xC2\xB7  5 people  \xC2\xB7  last message 10 Dec 2026", ""},
                             {"3", "Sam", "@sam_  \xC2\xB7  friend, chat closed", "33"}};
            app.v_dc_what.set("voice");
        }
        for (int i = 0; i < 8; ++i) d->wipe_feed.push_back({t[i], now - 86400.0 * (30 + i * 3), i != 5, i == 5 ? "Cannot edit a message in an archived thread" : ""});
    }
    Card* q = p->add<Card>();
    app.eyebrow(q, "Which chat");
    Box* qr = ui::row(q, 10);
    qr->margin.t = 10;
    auto* fld = qr->add<Field>(&app.v_dc_del);
    fld->placeholder = "Chat ID or a friend's user ID";
    fld->flex = 1;
    fld->fixed_w = -1;
    fld->on_enter_key = [this] { wipe_click(); };
    qr->add<Button>("Choose chat", [this] { open_picker(); }, Button::Secondary, nullptr, 38);
    d->wipe_btn_box = ui::row(qr, 0);
    d->picked_lbl = app.label(q, "", F().small, Ink(&Theme::muted));
    d->picked_lbl->margin.t = 8;
    d->pick_box = col(q);
    if (!d->pick_watch) {
        d->pick_watch = true;
        app.v_dc_pick.watch_forever([this] { fill_picker(); });
        app.v_dc_del.watch_forever([this] { show_picked(); });
    }
    if (app.v_dc_what.get().empty()) app.v_dc_what.set("all");
    app.eyebrow(q, "What to delete")->margin.t = 16;
    Box* wr = ui::row(q, 0);
    wr->margin.t = 10;
    wr->add<Segmented>(&app.v_dc_what, std::vector<std::pair<std::string, std::string>>{
                                           {"all", "All"}, {"voice", "Voice messages"}, {"images", "Images"}, {"links", "Links"}});
    app.label(q, "Only your messages are deleted. A user ID means your DMs with them.", F().small,
              Ink(&Theme::faint), true)
        ->margin.t = 12;
    show_picked();
    fill_picker();
    d->wipe_box = col(p);
    d->wipe_hist_box = col(p);
    fill_wipe();
    fill_wipe_history();
}

void WrappedUi::wipe_button() {
    Box* b = d->wipe_btn_box;
    if (!b) return;
    b->clear();
    if (wipe_running())
        b->add<Button>("Stop", [this] { wipe_click(); }, Button::Secondary, nullptr, 38);
    else
        b->add<Button>(d->wipe_armed ? "Sure? Click again" : "Delete", [this] { wipe_click(); }, Button::Danger,
                       nullptr, 38);
    b->relayout();
}

void WrappedUi::wipe_click() {
    if (wipe_running()) {
        d->wipe->stop();
        d->wipe_label = "Stopping\xE2\x80\xA6";
        if (d->wipe_lbl) d->wipe_lbl->set_text(d->wipe_label);
        return;
    }
    std::string id = digits_of(app.v_dc_del.get());
    if (id.size() < 15 || id.size() > 21) {
        app.toast("That's not a Discord ID. It's a long number.", glyph::WARN);
        return;
    }
    std::string tok = token();
    if (tok.empty()) {
        app.toast("Log in with Discord first.", glyph::WARN);
        return;
    }
    if (!d->wipe_armed) {
        d->wipe_armed = true;
        wipe_button();
        int gen = ++d->wipe_arm_gen;
        app.after(4000, [this, gen] {
            if (gen != d->wipe_arm_gen || !d->wipe_armed) return;
            d->wipe_armed = false;
            wipe_button();
        });
        return;
    }
    d->wipe_armed = false;
    d->wipe_live = true;
    d->wipe_demo = false;
    d->wipe_chat.clear();
    d->wipe_err.clear();
    d->wipe_label = "Starting\xE2\x80\xA6";
    d->wipe_del = d->wipe_fail = 0;
    d->wipe_total = -1;
    d->wipe_eta = -1;
    d->wipe_rate = 0;
    d->wipe_feed.clear();
    App* a = &app;
    d->pick_open = false;
    fill_picker();
    d->wipe = std::make_shared<MessageWiper>(tok, id, app.v_dc_what.get(), [a, this](WipeMsg m) { a->post([this, m] { on_wipe_msg(m); }); });
    d->wipe->start();
    fill_wipe();
}

void WrappedUi::on_wipe_msg(const WipeMsg& m) {
    if (!m.chat.empty() && m.chat != d->wipe_chat) {
        d->wipe_chat = m.chat;
        if (d->wipe_title) d->wipe_title->set_text(m.chat);
    }
    d->wipe_del = m.deleted;
    d->wipe_fail = m.failed;
    d->wipe_total = m.total;
    d->wipe_eta = m.eta;
    d->wipe_rate = m.per_min;
    switch (m.kind) {
    case WipeMsg::Status: d->wipe_label = m.label; break;
    case WipeMsg::Deleted:
    case WipeMsg::Failed:
        {
            size_t before = d->wipe_feed.size();
            d->wipe_feed.push_front({m.text, m.ts, m.kind == WipeMsg::Deleted, m.error});
            while (d->wipe_feed.size() > FEED_MAX) d->wipe_feed.pop_back();
            if (before < FEED_SHOWN || !d->wipe_feed_cv) fill_wipe_feed();
            d->wipe_feed_off = -FEED_ROW;
            anim().run("wipe_feed", 320, [this](double t) {
                d->wipe_feed_off = -FEED_ROW * static_cast<float>(1.0 - t);
                if (d->wipe_feed_cv) d->wipe_feed_cv->invalidate();
            });
        }
        if (d->wipe_label.find("wait") != std::string::npos || d->wipe_label.find("Counting") == 0 ||
            d->wipe_label.find("Reading") == 0)
            d->wipe_label = "Deleting\xE2\x80\xA6";
        break;
    default: {
        bool stopped = m.kind == WipeMsg::Stopped;
        d->wipe_err = m.kind == WipeMsg::Error ? m.error : "";
        d->wipe_label = stopped ? "Stopped" : m.kind == WipeMsg::Error ? "Didn't finish" : "Done";
        if (m.run) {
            Json runs = Json::array();
            runs.push_back(*m.run);
            for (auto& r : d->wipe_hist.arr())
                if (runs.size() < 100) runs.push_back(r);
            d->wipe_hist = std::move(runs);
            save_wipe_history(d->wipe_hist);
            d->wipe_open.clear();
        }
        d->wipe.reset();
        if (m.kind == WipeMsg::Done)
            app.toast(m.deleted ? "Deleted " + commas(m.deleted) + (m.deleted == 1 ? " message." : " messages.")
                                : "Nothing of yours to delete there.",
                      glyph::CHECK);
        fill_wipe();
        fill_wipe_history();
        return;
    }
    }
    update_wipe();
}

std::string WrappedUi::wipe_stats(int which) const {
    switch (which) {
    case 0: return commas(d->wipe_del);
    case 1:
        return d->wipe_total < 0 ? "\xE2\x80\xA6"
                                 : commas(std::max<int64_t>(0, d->wipe_total - d->wipe_del - d->wipe_fail));
    case 2: return commas(d->wipe_fail);
    default:
        if (!wipe_running() && !d->wipe_demo) return d->wipe_rate > 0 ? commas_f(d->wipe_rate, 0) + " / min" : "\xE2\x80\x94";
        if (d->wipe_eta >= 0 && d->wipe_total > 0) return d->wipe_eta < 60 ? std::string("< 1 min") : "~" + about(d->wipe_eta).substr(6);
        return "\xE2\x80\xA6";
    }
}

void WrappedUi::update_wipe() {
    if (d->wipe_lbl) d->wipe_lbl->set_text(wipe_sub());
    for (int i = 0; i < 4; ++i)
        if (d->wipe_n[i]) d->wipe_n[i]->set_text(wipe_stats(i));
    if (d->wipe_bar) d->wipe_bar->invalidate();
}

void WrappedUi::fill_wipe() {
    wipe_button();
    Box* b = d->wipe_box;
    if (!b) return;
    b->clear();
    d->wipe_lbl = d->wipe_title = nullptr;
    d->wipe_bar = nullptr;
    d->wipe_feed_box = nullptr;
    for (auto& n : d->wipe_n) n = nullptr;
    if (!d->wipe_live) {
        app.relayout();
        return;
    }
    Card* c = b->add<Card>();
    c->margin.t = 14;
    Box* head = ui::row(c, 10);
    Box* ht = col(head);
    ht->flex = 1;
    d->wipe_title = app.label(ht, d->wipe_chat.empty() ? "Finding the chat\xE2\x80\xA6" : d->wipe_chat, F().h2);
    d->wipe_lbl = app.label(ht, wipe_sub(), F().small, Ink(&Theme::muted));
    d->wipe_lbl->margin.t = 2;
    if (!d->wipe_err.empty()) app.label(ht, d->wipe_err + ".", F().small, Ink(&Theme::muted), true)->margin.t = 4;
    d->wipe_bar = c->add<Painter>(-1, 6, [this](Canvas& cv, RectF r) {
        float f = 0;
        if (d->wipe_total > 0)
            f = std::clamp(static_cast<float>(d->wipe_del + d->wipe_fail) / static_cast<float>(d->wipe_total), 0.0f, 1.0f);
        else if (d->wipe_total == 0)
            f = 1;
        paint_bar(cv, r, {{f, T().accent}});
    });
    d->wipe_bar->align = Align::Fill;
    d->wipe_bar->margin.t = 14;

    static const char* names[4] = {"Deleted", "Left", "Couldn't delete", ""};
    Box* st = ui::row(c, 12);
    st->margin.t = 16;
    st->cross = Align::Fill;
    for (int i = 0; i < 4; ++i) {
        Card* t = st->add<Card>(14, &Theme::card2);
        t->flex = 1;
        std::string nm = names[i];
        if (i == 3) nm = wipe_running() || d->wipe_demo ? "Time left" : "Speed";
        app.label(t, nm, F().small, Ink(&Theme::muted));
        d->wipe_n[i] = app.label(t, wipe_stats(i), with_size(F().hero, 20.0f));
        d->wipe_n[i]->margin.t = 8;
    }
    if (wipe_running() || d->wipe_demo) {
        double rate = d->wipe_rate;
        auto* sp = app.label(c, rate > 0 ? "About " + commas_f(rate, 0) + " a minute. Slows down by itself when Discord asks."
                                         : "About one a second. Slows down by itself when Discord asks.",
                             F().small, Ink(&Theme::faint), true);
        sp->margin.t = 10;
    }
    app.eyebrow(c, wipe_running() || d->wipe_demo ? "Deleting now" : "Last deleted")->margin.t = 18;
    d->wipe_feed_box = col(c);
    d->wipe_feed_box->margin.t = 6;
    fill_wipe_feed();
    app.relayout();
}

std::string WrappedUi::wipe_sub() const {
    std::string s = d->wipe_label;
    if ((wipe_running() || d->wipe_demo) && d->wipe_total > 0) {
        int64_t left = std::max<int64_t>(0, d->wipe_total - d->wipe_del - d->wipe_fail);
        s += "  \xC2\xB7  " + commas(left) + " to go";
        if (d->wipe_eta >= 60) {
            int64_t pm = std::max<int64_t>(1, static_cast<int64_t>(d->wipe_eta * 0.2 / 60.0 + 0.5));
            s += ", " + about(d->wipe_eta) + " left (\xC2\xB1 " + std::to_string(pm) + " min)";
        } else if (d->wipe_eta >= 0) {
            s += ", under a minute left";
        }
    }
    return s;
}

void WrappedUi::fill_wipe_feed() {
    Box* f = d->wipe_feed_box;
    if (!f) return;
    f->clear();
    d->wipe_feed_cv = nullptr;
    if (d->wipe_feed.empty()) {
        app.label(f, wipe_running() ? "Nothing yet." : "Nothing was deleted.", F().small, Ink(&Theme::faint))
            ->margin.t = 6;
        app.relayout();
        return;
    }
    size_t rows = std::min(d->wipe_feed.size(), FEED_SHOWN);
    d->wipe_feed_cv = f->add<Painter>(-1, FEED_ROW * rows, [this](Canvas& c, RectF r) {
        c.push_clip(r);
        float off = d->wipe_feed_off;
        float slide = FEED_ROW > 0 ? -off / FEED_ROW : 0;
        size_t i = 0;
        for (auto& it : d->wipe_feed) {
            float y = r.y + off + FEED_ROW * static_cast<float>(i);
            if (y > r.y + r.h) break;
            float a = 1;
            if (i == 0) a = 1 - slide;
            if (y + FEED_ROW > r.y + r.h) a = std::max(0.0f, (r.y + r.h - y) / FEED_ROW) * 0.6f;
            RectF row{r.x, y, r.w, FEED_ROW};
            if (i) c.fill_rect({r.x, y, r.w, 1}, T().line.with_alpha(T().line.a * a));
            std::string right = it.ok ? when(it.ts) : "Kept: " + it.err;
            float rw = std::min(r.w * 0.45f, 210.0f);
            c.text(it.text, F().body, {row.x, row.y, row.w - rw - 12, row.h},
                   (it.ok ? T().text : T().muted).with_alpha(a), HAlign::Left, VAlign::Middle, false, true);
            c.text(right, F().small, {row.x + row.w - rw, row.y, rw, row.h}, T().faint.with_alpha(T().faint.a * a),
                   HAlign::Right, VAlign::Middle, false, true);
            ++i;
        }
        c.pop_clip();
    });
    d->wipe_feed_cv->align = Align::Fill;
    d->wipe_feed_cv->margin.t = 4;
    app.relayout();
}

void WrappedUi::fill_wipe_history() {
    Box* b = d->wipe_hist_box;
    if (!b) return;
    b->clear();
    const Json& runs = d->wipe_hist;
    if (runs.empty()) {
        app.relayout();
        return;
    }
    Box* hr = ui::row(b, 10);
    hr->margin.t = 22;
    auto* eb = app.eyebrow(hr, "History");
    eb->flex = 1;
    hr->add<Button>(d->wipe_clear_armed ? "Sure? Click again" : "Clear history", [this] {
        if (!d->wipe_clear_armed) {
            d->wipe_clear_armed = true;
            fill_wipe_history();
            app.after(4000, [this] {
                if (!d->wipe_clear_armed) return;
                d->wipe_clear_armed = false;
                fill_wipe_history();
            });
            return;
        }
        d->wipe_clear_armed = false;
        d->wipe_hist = Json::array();
        d->wipe_open.clear();
        save_wipe_history(d->wipe_hist);
        fill_wipe_history();
    }, Button::Ghost, nullptr, 30);
    Card* c = b->add<Card>();
    c->margin.t = 10;
    size_t n_runs = d->wipe_hist_all ? runs.size() : std::min(runs.size(), HIST_SHOWN);
    for (size_t i = 0; i < n_runs; ++i) {
        const Json& r = runs[i];
        if (i) c->add<Separator>()->margin = Pad(0, 12, 0, 12);
        Box* row = ui::row(c, 12);
        Box* mid = col(row);
        mid->flex = 1;
        std::string kind = r["kind"].str();
        std::string title = r["chat"].str();
        if (kind == "dm") title = "DMs with " + title;
        app.label(mid, title, F().bodyb);
        std::string only = wipe_what_label(r["what"].str());
        std::string sub = commas(r["deleted"].as_int()) + (only.empty() ? " deleted" : " " + only + " deleted");
        if (r["failed"].as_int()) sub += "  \xC2\xB7  " + commas(r["failed"].as_int()) + " kept";
        sub += "  \xC2\xB7  " + when(r["at"].as_num());
        if (r["secs"].as_num() >= 1) sub += "  \xC2\xB7  took " + fmt_duration(r["secs"].as_num());
        std::string stt = r["status"].str();
        if (stt == "stopped") sub += "  \xC2\xB7  stopped";
        else if (stt == "error") sub += "  \xC2\xB7  didn't finish";
        app.label(mid, sub, F().small, Ink(&Theme::muted), true)->margin.t = 2;
        bool open = d->wipe_open.count(i) != 0;
        const Json& items = r["items"];
        if (!items.empty())
            row->add<Button>(open ? "Hide" : "Show", [this, i] {
                if (!d->wipe_open.erase(i)) d->wipe_open.insert(i);
                fill_wipe_history();
            }, Button::Chip, nullptr, 30);
        row->add<Button>("Export as .txt", [this, i] {
            if (i >= d->wipe_hist.size()) return;
            fs::path f = export_run(d->wipe_hist[i]);
            if (f.empty()) {
                app.toast("Couldn't save the file.", glyph::WARN);
                return;
            }
            platform::open_url(f.wstring());
            app.toast("Saved to Downloads\\Yoizentra Discord.", glyph::CHECK);
        }, Button::Chip, nullptr, 30);
        row->add<Button>("Again", [this, id = r["id"].str(), what = r["what"].str()] {
            app.v_dc_del.set(id);
            app.v_dc_what.set(what.empty() ? "all" : what);
            app.toast("Click Delete to go through this chat again.", glyph::INFO);
        }, Button::Ghost, nullptr, 30);
        if (!open) continue;
        auto* sv = c->add<ScrollView>();
        sv->right_gap = 10;
        sv->margin = Pad(0, 10, 0, 0);
        sv->fixed_h = std::min<float>(5.0f, static_cast<float>(items.size())) * 26.0f;
        Box* list = sv->body;
        size_t shown = 0;
        for (auto& it : items.arr()) {
            if (shown >= 2000) break;
            Box* lr = ui::row(list, 10);
            lr->fixed_h = 26;
            ++shown;
            auto* t = app.label(lr, it["t"].str(), F().small,
                                it.contains("err") ? Ink(&Theme::faint) : Ink(&Theme::text));
            t->flex = 1;
            app.label(lr, when(it["ts"].as_num()), F().small, Ink(&Theme::faint));
        }
        if (items.size() > shown)
            app.label(c, "and " + commas(static_cast<int64_t>(items.size() - shown)) + " more", F().small,
                      Ink(&Theme::faint))
                ->margin.t = 6;
    }
    if (runs.size() > HIST_SHOWN) {
        auto* more = c->add<Button>(d->wipe_hist_all ? "Show less" : "Show all " + std::to_string(runs.size()), [this] {
            d->wipe_hist_all = !d->wipe_hist_all;
            fill_wipe_history();
        }, Button::Ghost, nullptr, 30);
        more->margin.t = 12;
    }
    app.relayout();
}

void WrappedUi::open_picker() {
    d->pick_open = !d->pick_open;
    if (d->pick_open && d->pick_items.empty() && !d->pick_busy) {
        std::string tok = token();
        if (tok.empty()) {
            app.toast("Log in with Discord first.", glyph::WARN);
            d->pick_open = false;
            return;
        }
        d->pick_busy = true;
        d->pick_err.clear();
        App* a = &app;
        app.bg([this, a, tok] {
            auto items = std::make_shared<std::vector<Impl::PickItem>>();
            auto err = std::make_shared<std::string>();
            try {
                Json chans = discord_api(tok, "/users/@me/channels");
                std::vector<const Json*> list;
                for (auto& c : chans.arr()) {
                    int64_t t = c["type"].as_int(-1);
                    if (t == 1 || t == 3) list.push_back(&c);
                }
                auto last = [](const Json* c) {
                    std::string s = id_of((*c)["last_message_id"]);
                    return s.empty() ? 0ull : std::strtoull(s.c_str(), nullptr, 10);
                };
                std::stable_sort(list.begin(), list.end(), [&](const Json* x, const Json* y) { return last(x) > last(y); });
                std::set<std::string> have;
                for (auto* c : list) {
                    const Json& rec = (*c)["recipients"];
                    Impl::PickItem it;
                    it.id = id_of((*c)["id"]);
                    if ((*c)["type"].as_int() == 1) {
                        if (rec.empty()) continue;
                        it.uid = id_of(rec[size_t(0)]["id"]);
                        it.name = user_label(rec[size_t(0)]);
                        it.sub = "@" + rec[size_t(0)]["username"].str();
                        have.insert(it.uid);
                    } else {
                        std::vector<std::string> names;
                        for (auto& u : rec.arr()) names.push_back(user_label(u));
                        it.name = (*c)["name"].str();
                        if (it.name.empty()) it.name = names.empty() ? "Group" : join(names, ", ");
                        it.sub = "Group  \xC2\xB7  " + std::to_string(rec.size() + 1) + " people";
                    }
                    double ts = snowflake_time((*c)["last_message_id"]);
                    if (ts > 0) it.sub += "  \xC2\xB7  last message " + fmt_date(ts);
                    items->push_back(std::move(it));
                }
                Json rels = discord_api(tok, "/users/@me/relationships");
                std::vector<Impl::PickItem> more;
                for (auto& r : rels.arr()) {
                    if (r["type"].as_int() != 1) continue;
                    const Json& u = r["user"];
                    std::string uid = id_of(u["id"]);
                    if (uid.empty() || have.count(uid)) continue;
                    more.push_back({uid, user_label(u), "@" + u["username"].str() + "  \xC2\xB7  friend, chat closed", uid});
                }
                std::sort(more.begin(), more.end(), [](auto& x, auto& y) { return lower(x.name) < lower(y.name); });
                items->insert(items->end(), more.begin(), more.end());
            } catch (const AuthError&) {
                *err = "Discord didn't accept your sign-in. Log in again";
            } catch (const std::exception& e) {
                *err = e.what();
            }
            a->post([this, items, err] {
                d->pick_busy = false;
                d->pick_err = *err;
                d->pick_items = std::move(*items);
                fill_picker();
            });
        });
    }
    fill_picker();
}

void WrappedUi::fill_picker() {
    Box* b = d->pick_box;
    if (!b) return;
    b->clear();
    if (!d->pick_open) {
        app.relayout();
        return;
    }
    Card* c = b->add<Card>(14, &Theme::card2);
    c->margin.t = 12;
    if (d->pick_busy) {
        app.label(c, "Getting your chats\xE2\x80\xA6", F().small, Ink(&Theme::muted));
    } else if (!d->pick_err.empty()) {
        app.label(c, d->pick_err + ".", F().small, Ink(&Theme::muted), true);
    } else {
        auto* sf = c->add<Field>(&app.v_dc_pick);
        sf->placeholder = "Search chats";
        sf->icon = "\xEE\x9C\xA1";
        sf->fixed_w = -1;
        std::string q = lower(trim(app.v_dc_pick.get()));
        int shown = 0, matched = 0;
        for (auto& it : d->pick_items) {
            if (!q.empty() && lower(it.name).find(q) == std::string::npos && lower(it.sub).find(q) == std::string::npos)
                continue;
            if (++matched > 40) continue;
            if (shown) c->add<Separator>()->margin = Pad(0, 8, 0, 8);
            else c->add<Spacer>(0, 12);
            ++shown;
            Box* r = ui::row(c, 12);
            user_pic(r, it.uid.empty() ? it.id : it.uid, 32, it.name);
            Box* mid = col(r);
            mid->flex = 1;
            app.label(mid, it.name, F().bodyb);
            app.label(mid, it.sub, F().small, Ink(&Theme::muted));
            r->add<Button>("Choose", [this, id = it.id, name = it.name] {
                d->picked_id = id;
                d->picked_name = name;
                d->pick_open = false;
                app.v_dc_del.set(id);
                fill_picker();
            }, Button::Chip, nullptr, 30);
        }
        if (matched == 0)
            app.label(c, d->pick_items.empty() ? "No chats." : "No chat matches that.", F().small, Ink(&Theme::faint))
                ->margin.t = 12;
        else if (matched > shown)
            app.label(c, std::to_string(matched - shown) + " more, search to find them", F().small, Ink(&Theme::faint))
                ->margin.t = 10;
    }
    app.relayout();
}

void WrappedUi::show_picked() {
    if (!d->picked_lbl) return;
    bool same = !d->picked_id.empty() && digits_of(app.v_dc_del.get()) == d->picked_id;
    d->picked_lbl->set_text(same ? "Chosen: " + d->picked_name : "");
    d->picked_lbl->visible = same;
    app.relayout();
}

}
