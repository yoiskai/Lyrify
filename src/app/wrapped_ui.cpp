#include <cstdlib>
#include "app/wrapped_ui.h"

#include <cmath>

#include "app/wrapped_parts.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "wrapped/textscan.h"
#include "wrapped/view.h"

namespace ly::app {

using namespace wrapped;

static const std::vector<PageDef>& wr_pages() {
    static const std::vector<PageDef> p = {
        {"wr_overview", "\xEE\xA0\x8F", "Overview", "Wrapped"}, {"wr_people", "\xEE\x9C\x96", "People", "Wrapped"},
        {"wr_voice", "\xEE\x9C\xA0", "Voice", "Wrapped"},       {"wr_servers", "\xEE\x9D\xB4", "Servers", "Wrapped"},
        {"wr_fun", "\xEE\x9D\xAE", "Emoji & words", "Wrapped"}, {"wr_profiles", "\xEE\xA0\x9C", "Profiles", "Wrapped"},
        {"wr_scan", "\xEE\x9C\xA1", "Scan", "Wrapped"},
    };
    return p;
}
static const std::vector<PageDef>& wr_start() {
    static const std::vector<PageDef> p = {{"wr_start", "\xEE\x9D\xA8", "Get started", "Wrapped"}};
    return p;
}
static const PageDef DELETE_PAGE = {"wr_delete", "\xEE\x9D\x8D", "Delete messages", "Discord"};
static const PageDef SAVE_PAGE = {"wr_save", "\xEE\xA2\x96", "Save profile", "Discord"};

Color hexc(const char* h) { return Color::hex(h); }

WrappedUi::WrappedUi(App& a) : d(std::make_unique<Impl>()), app(a) {
    Json hid = app.cfg.get("wr_hidden");
    if (hid.is_array())
        for (auto& x : hid.arr()) {
            std::string s = x.is_string() ? x.as_str() : (x.is_int() ? std::to_string(x.as_int()) : "");
            bool digits = !s.empty();
            for (char c : s) digits = digits && c >= '0' && c <= '9';
            if (digits) d->hidden.insert(s);
        }
    Json w = load_wrapped();
    if (!w.is_null()) d->wrapped = std::make_shared<const Json>(std::move(w));
    d->book = std::make_shared<ProfileBook>();
    d->book->set_hidden(d->hidden);
    for (auto& p : wr_pages()) d->dirty.insert(p.key);
    if (const char* wf = std::getenv("YOIZENTRA_WHO")) {
        Json j;
        std::string txt;
        if (read_file(fs::path(widen(wf)), txt) && Json::try_parse(txt, j) && j.is_object())
            d->who = std::make_shared<const Json>(std::move(j));
    }
}

WrappedUi::~WrappedUi() = default;

void WrappedUi::start() {
    voice_sync();
    if (std::getenv("YOIZENTRA_STORY") && d->wrapped && app.category == "wrapped") when_ready([this] { story(); });
}

void WrappedUi::shutdown() {
    if (d->scan) d->scan->stop();
    if (d->who_scan) d->who_scan->stop();
    if (d->wipe) d->wipe->stop();
    if (d->voice) d->voice->stop();
    for (int i = 0; i < 20 && d->voice && d->voice->alive(); ++i) sleep_s(0.05);
    d->book->save();
}

gfx::Image::Ptr WrappedUi::logo(int px_dip) {
    int px = static_cast<int>(px_dip * app.scale());
    return gfx::render_offscreen(px, px, app.scale(), [&](Canvas& c) {
        c.clear(Color{0, 0, 0, 0});
        paint_tile(c, {0, 0, static_cast<float>(px_dip), static_cast<float>(px_dip)}, "\xEE\xA2\xBD",
                   hexc("#a855f7"), 0.28f);
    });
}

std::vector<PageDef> WrappedUi::page_list() const {
    std::vector<PageDef> l = d->wrapped && !token().empty() ? wr_pages() : wr_start();
    if (!token().empty()) {
        l.push_back(DELETE_PAGE);
        l.push_back(SAVE_PAGE);
    }
    return l;
}

std::vector<PageDef> WrappedUi::menu_pages() const {
    std::vector<PageDef> l = wr_pages();
    l.push_back(DELETE_PAGE);
    l.push_back(SAVE_PAGE);
    return l;
}

std::vector<std::string> WrappedUi::hidden_sorted() const { return {d->hidden.begin(), d->hidden.end()}; }

int WrappedUi::days() const {
    try {
        return std::stoi(app.v_wr_days.get());
    } catch (...) {
        return 365;
    }
}

std::string WrappedUi::token() const {
    return clean_token(app.v_dc.get());
}

Json WrappedUi::voice_log() {
    if (d->voice && d->voice->alive()) return d->voice->snapshot();
    return load_voice();
}

std::shared_ptr<const Json> WrappedUi::view() {
    if (!d->wrapped) return nullptr;
    std::string hid = join(hidden_sorted(), ",");
    if (d->view && d->view_src == d->wrapped.get() && d->view_hid == hid && d->view_voice == d->voice_ver) return d->view;
    d->view_src = d->wrapped.get();
    d->view_hid = hid;
    d->view_voice = d->voice_ver;
    d->view = std::make_shared<const Json>(wrapped_view(*d->wrapped, d->hidden, voice_log()));
    return d->view;
}

gfx::Image::Ptr WrappedUi::pic_file(const std::string& fname, float px_dip) {
    if (fname.empty()) return nullptr;
    int px = std::max(8, static_cast<int>(px_dip * app.scale() + 0.5f));
    std::string key = fname + "@" + std::to_string(px);
    auto it = d->pics.find(key);
    if (it != d->pics.end()) return it->second;
    fs::path path = fname.rfind("pi:", 0) == 0 ? profile_img_dir() / widen(fname.substr(3))
                                                : wrapped_img_dir() / widen(fname);
    gfx::Image::Ptr out;
    if (auto im = gfx::Image::load_file(path.wstring()))
        if (auto sq = im->square()) out = sq->resized(px, px);
    if (d->pics.size() > 2000) d->pics.clear();
    d->pics[key] = out;
    return out;
}

gfx::Image::Ptr WrappedUi::user_img(const std::string& uid, const Json& entry) {
    std::string f = entry["img"].str();
    if (f.empty() && d->wrapped) f = (*d->wrapped)["imgs"]["u:" + uid].str();
    if (f.empty()) {
        std::string pf = d->book->current_avatar_file(uid);
        if (!pf.empty()) f = "pi:" + pf;
    }
    return pic_file(f, 96);
}

gfx::Image::Ptr WrappedUi::guild_img(const std::string& gid, const Json& entry) {
    std::string f = entry["img"].str();
    if (f.empty() && d->wrapped) f = (*d->wrapped)["imgs"]["g:" + gid].str();
    return pic_file(f, 96);
}

gfx::Image::Ptr WrappedUi::emoji_img(const std::string& key) {
    std::string f;
    if (d->wrapped) f = (*d->wrapped)["emoji_img"][key].str();
    if (f.empty() && d->who) f = (*d->who)["emoji_img"][key].str();
    return f.empty() ? nullptr : pic_file(f, 96);
}

gfx::Image::Ptr WrappedUi::wrapped_pic(const std::string& key) {
    std::string f;
    if (d->wrapped) f = (*d->wrapped)["imgs"][key].str();
    return f.empty() ? nullptr : pic_file(f, 86);
}

Widget* WrappedUi::user_pic(Widget* parent, const std::string& uid, float px, const std::string& name,
                            const Json& entry) {
    return parent->add<Avatar>(px, user_img(uid, entry), name, uid, 0.5f);
}

Widget* WrappedUi::guild_pic(Widget* parent, const std::string& gid, float px, const std::string& name,
                             const Json& entry) {
    return parent->add<Avatar>(px, guild_img(gid, entry), name, gid, 0.28f);
}

void WrappedUi::toggle() {
    if (d->running()) {
        d->scan->stop();
        d->prog_label = "Stopping\xE2\x80\xA6";
        return;
    }
    std::string tok = token();
    if (tok.empty()) {
        app.toast("Log in with Discord first.", glyph::WARN);
        if (app.category == "wrapped") app.show_page(d->wrapped ? "wr_scan" : "wr_start");
        return;
    }
    d->error.clear();
    d->prog_done = 0;
    d->prog_total = 1;
    d->prog_label = "Connecting to Discord\xE2\x80\xA6";
    d->ex_msgs = 0;
    d->ex_eta = -1;
    App* a = &app;
    d->scan = std::make_shared<WrappedScan>(tok, days(), d->hidden, d->book, voice_log(), [a, this](ScanMsg m) {
        a->post([this, m] { on_scan_msg(m); });
    });
    d->scan->start();
    app.schedule_tick(50);
}

void WrappedUi::on_scan_msg(const ScanMsg& m) {
    switch (m.kind) {
    case ScanMsg::Progress:
        d->prog_done = m.done;
        d->prog_total = m.total;
        d->prog_label = m.label;
        d->ex_msgs = m.msgs;
        d->ex_eta = m.eta;
        break;
    case ScanMsg::Done: {
        bool first = !d->wrapped;
        d->wrapped = m.result;
        d->pics.clear();
        d->prog_done = d->prog_total = 0;
        d->prog_label.clear();
        app.last_page["wrapped"] = "wr_overview";
        if (app.category == "wrapped") {
            refresh_all();
            if (first) {
                app.rebuild_sidebar();
                app.page_.clear();
                app.show_page("wr_overview", false);
            }
            when_ready([this] { story(); });
        } else {
            d->story_pending = true;
            refresh_all();
            app.toast("Your Discord Wrapped is ready. Open the Wrapped tab.", glyph::CHECK, 6000);
        }
        break;
    }
    case ScanMsg::Error:
        d->error = m.error;
        app.toast("Wrapped scan failed: " + m.error, glyph::WARN, 6000);
        break;
    case ScanMsg::Stopped:
        d->prog_done = d->prog_total = 0;
        d->prog_label.clear();
        app.toast("Scan stopped.", glyph::INFO);
        break;
    }
}

void WrappedUi::when_ready(std::function<void()> fn) { app.after(80, std::move(fn)); }

void WrappedUi::del() {
    std::error_code ec;
    fs::remove(wrapped_path(), ec);
    for (auto& f : fs::directory_iterator(wrapped_img_dir(), ec))
        if (f.path().extension() == ".png") fs::remove(f.path(), ec);
    d->wrapped.reset();
    d->view.reset();
    d->pics.clear();
    app.toast("Wrapped results deleted from this PC. Voice time and profile history stay.", glyph::CHECK);
    app.last_page["wrapped"] = "wr_start";
    if (app.category == "wrapped") {
        app.rebuild_sidebar();
        app.page_.clear();
        app.show_page("wr_start", false);
    }
}

void WrappedUi::refresh_all() {
    for (auto& p : wr_pages()) d->dirty.insert(p.key);
    d->dirty.insert("wr_start");
    if (app.category == "wrapped" && d->dirty.count(app.page())) render(app.page());
}

void WrappedUi::on_show(const std::string& key) {
    if ((key == "wr_servers" || key == "wr_overview") && d->wrapped && !d->running() && mono() - d->names_at > 60) {
        d->names_at = mono();
        bool unnamed = false;
        for (auto& ch : (*d->wrapped)["channels"].arr()) unnamed = unnamed || ch["name"].str().empty();
        if (unnamed) {
            Json w = load_wrapped();
            int before = 0, after = 0;
            for (auto& ch : (*d->wrapped)["channels"].arr()) before += ch["name"].str().empty();
            for (auto& ch : w["channels"].arr()) after += ch["name"].str().empty();
            if (!w.is_null() && after < before) {
                d->wrapped = std::make_shared<const Json>(std::move(w));
                d->view.reset();
                for (auto& p : wr_pages()) d->dirty.insert(p.key);
            }
        }
    }
    if (d->dirty.count(key)) render(key);
}

void WrappedUi::on_theme() {
    if (!app.shell_) return;
    for (auto& p : wr_pages()) d->dirty.insert(p.key);
    if (app.category == "wrapped" && d->dirty.count(app.page())) render(app.page());
}

void WrappedUi::on_enter_category() {
    if (d->story_pending && d->wrapped) when_ready([this] { story(); });
}

void WrappedUi::voice_sync() {
    app.cancel(d->voice_job);
    std::string tok = token();
    bool want = app.v_wr_voice.get() && !tok.empty();
    if (d->voice && d->voice->alive()) {
        if (want && d->voice->token() == tok) return;
        d->voice->stop();
        d->voice_job = app.after(500, [this] {
            d->voice_job = 0;
            voice_sync();
        });
        return;
    }
    if (want) {
        App* a = &app;
        d->voice = std::make_shared<VoiceTracker>(tok, d->book, d->hidden, [a, this] {
            a->post([this] {
                ++d->voice_ver;
                for (const char* k : {"wr_voice", "wr_overview", "wr_profiles"})
                    if (app.page() != k) d->dirty.insert(k);
            });
        });
        d->voice->start();
    } else if (d->voice && !d->voice->alive()) {
        if (!app.v_wr_voice.get() || tok.empty()) d->voice.reset();
    }
}

void WrappedUi::voice_sync_soon() {
    app.cancel(d->voice_job);
    d->voice_job = app.after(1500, [this] {
        d->voice_job = 0;
        voice_sync();
    });
}

std::pair<std::string, Color> WrappedUi::voice_status() {
    auto& tr = d->voice;
    if (!app.v_wr_voice.get()) return {"Off", T().faint};
    if (token().empty()) return {"Needs your Discord token", AMBER};
    if (!tr || !tr->alive()) {
        if (tr) {
            auto st = tr->status();
            if (st.state == "error") return {"Stopped: " + st.detail, DANGER};
        }
        return {"Starting\xE2\x80\xA6", T().muted};
    }
    auto st = tr->status();
    if (st.state == "live") {
        if (st.in_voice)
            return {"Live. You're in #" + st.channel + " with " + std::to_string(st.others) +
                        (st.others == 1 ? " person" : " people"),
                    GREEN};
        return {"Live. Counting whenever you join a voice channel", GREEN};
    }
    if (st.state == "retry") return {"Reconnecting\xE2\x80\xA6 (" + st.detail + ")", AMBER};
    return {"Connecting to Discord\xE2\x80\xA6", T().muted};
}

void WrappedUi::voice_refresh() {
    ++d->voice_ver;
    d->dirty.insert("wr_voice");
    app.after(20, [this] { render("wr_voice"); });
}

void WrappedUi::clear_profiles() {
    if (!d->clear_armed) {
        d->clear_armed = true;
        app.toast("Press Clear profile history again to delete it.", glyph::WARN);
        app.after(4000, [this] { d->clear_armed = false; });
        return;
    }
    d->clear_armed = false;
    d->book->clear();
    d->pics.clear();
    app.toast("Profile history cleared.", glyph::CHECK);
    d->dirty.insert("wr_profiles");
    app.after(20, [this] { render("wr_profiles"); });
}

std::string WrappedUi::eta() const {
    std::vector<std::string> bits;
    if (d->ex_msgs) bits.push_back(fmt_num(d->ex_msgs) + " messages read");
    if (d->ex_eta > 0)
        bits.push_back(d->ex_eta >= 60 ? "about " + fmt_hm(std::max(60.0, d->ex_eta)) + " left"
                                       : "less than a minute left");
    return join(bits, "  \xC2\xB7  ");
}

bool WrappedUi::update_view(bool hidden) {
    bool running = d->running();
    std::string status = running ? "running" : (!d->error.empty() ? "error" : "idle");
    if (hidden) return false;
    std::string key = std::string("wr") + (running ? "1" : "0") + (d->wrapped ? "1" : "0");
    if (key != app.btn_key_) {
        app.btn_key_ = key;
        if (running) app.btn_->update_look("Stop scan", Button::Danger, "", true);
        else app.btn_->update_look(d->wrapped ? "Scan again" : "Start scan", Button::Primary, "", true);
    }
    int64_t done = d->prog_done, total = d->prog_total;
    std::string log;
    if (running)
        log = total > 1 ? std::to_string(done * 100 / std::max<int64_t>(1, total)) + "%  \xC2\xB7  " + d->prog_label
                        : d->prog_label;
    else if (!d->error.empty()) log = d->error;
    else if (d->wrapped) log = "Last scan " + ago((*d->wrapped)["when"].as_num());
    else log = "Not scanned yet";
    app.status_lbl_->set_text(running ? "Scanning\xE2\x80\xA6" : (status == "error" ? "Error" : "Ready"));
    app.log_lbl_->set_text(log);
    if (app.dot_status_ != status || running) {
        app.dot_status_ = running ? "running" : status;
        app.dot_->invalidate();
    }
    float frac = (running && total) ? std::min(1.0f, static_cast<float>(done) / total) : 0.0f;
    if (d->bar) {
        float f = running ? frac : (d->wrapped ? 1.0f : 0.0f);
        if (f != d->bar_frac) {
            d->bar_frac = f;
            d->bar->invalidate();
        }
        std::string e = eta();
        d->prog_lbl->set_text(running ? log + (e.empty() ? "" : "\n" + e)
                                      : (d->wrapped ? "Done." : "Ready."));
    }
    if (d->form && d->loader) {
        std::string mode = running ? "load" : "form";
        if (d->gate_mode != mode) {
            d->gate_mode = mode;
            d->form->visible = !running;
            d->loader->visible = running;
            d->form->relayout();
            app.relayout();
        }
        if (running) {
            d->load_frac = frac;
            d->load_lbl->set_text(d->prog_label);
            d->load_eta->set_text(eta());
            d->load_cv->invalidate();
            d->load_bar->invalidate();
        }
    }
    for (Label* l : {d->vc_lbl, d->vc_lbl2}) {
        if (!l) continue;
        auto [text, col] = voice_status();
        l->set_text("\xE2\x97\x8F  " + text);
        l->color = Ink(col);
        l->invalidate();
    }
    return running && anim().enabled;
}

void WrappedUi::build_page(const std::string& key, Box* p) {
    if (key == "wr_start") return page_start(p);
    if (key == "wr_scan") return page_scan(p);
    if (key == "wr_save") return page_save(p);
    if (key == "wr_delete") return page_delete(p);
    struct T3 {
        const char* key;
        const char* title;
        const char* sub;
    };
    static const T3 heads[] = {
        {"wr_overview", "Discord Wrapped", "Your Discord year in numbers."},
        {"wr_people", "People", "Who you talk to the most, up close: calls, streaks, who texts first."},
        {"wr_voice", "Voice", "How long you sat on voice and calls, and with whom."},
        {"wr_servers", "Servers", "Where you were the most active."},
        {"wr_fun", "Emoji & words", "Your top emoji, reactions, words and habits."},
        {"wr_profiles", "Profiles",
         "Name and avatar changes of your friends and the people you talk to, plus how long you've been friends."},
    };
    for (auto& h : heads) {
        if (key != h.key) continue;
        app.header(p, key, h.title, h.sub);
        Box* box = col(p);
        d->boxes[key] = box;
        d->dirty.insert(key);
        render(key);
        return;
    }
}

void WrappedUi::render(const std::string& key) {
    if (key == "wr_scan") {
        d->dirty.erase(key);
        return;
    }
    auto it = d->boxes.find(key);
    if (it == d->boxes.end() || !app.built(key)) return;
    d->dirty.erase(key);
    Box* box = it->second;
    if (key == "wr_voice") d->vc_lbl = nullptr;
    box->clear();
    if (auto v = view()) {
        const Json& w = *v;
        if (key == "wr_overview") fill_overview(box, w);
        else if (key == "wr_people") fill_people(box, w);
        else if (key == "wr_voice") fill_voice(box, w);
        else if (key == "wr_servers") fill_servers(box, w);
        else if (key == "wr_fun") fill_fun(box, w);
        else if (key == "wr_profiles") fill_profiles(box, w);
    }
    bump_layout_gen();
    app.relayout();
}

void WrappedUi::page_start(Box* p) {
    Box* gate = col(p);
    d->gate_mode.clear();
    gate->add<Banner>(210, STORY_THEMES[0], [this](Canvas& c, RectF r) {
        paint_tile(c, {r.x + 30, r.y + 30, 58, 58}, "\xEE\xA2\xBD", hexc("#a855f7"), 0.28f);
        c.text("Your Discord Wrapped", with_size(F().h1, 26), {r.x + 30, r.y + 100, r.w - 60, 50}, T().text);
        c.text("Who you talk to the most, your top emoji, voice time, streaks and more, told as a story.",
               F().body, {r.x + 30, r.y + 150, r.w - 60, 50}, T().muted, HAlign::Left, VAlign::Top, true);
    });

    Card* f = gate->add<Card>(24);
    f->margin.t = 14;
    d->form = f;
    Box* r = ui::row(f, 14);
    r->cross = Align::Start;
    r->add<Painter>(40, 40, [](Canvas& c, RectF rr) { paint_tile(c, rr, "\xEE\xA3\x97", hexc("#f59e0b")); });
    Box* tx = col(r);
    tx->flex = 1;
    app.label(tx, "Your Discord account", F().h2);
    app.label(tx, "Log in, or paste a token below.", F().small, Ink(&Theme::muted), true)->margin.t = 2;
    tx->margin.r = 4;
    r->add<Button>("Log in with Discord", [this] { app.discord_login(); }, Button::Primary, "\xEE\xA3\x97", 38, -1,
                   std::nullopt, 12);
    auto* fld = f->add<Field>(&app.v_dc, true);
    fld->fixed_w = -1;
    fld->margin.t = 16;
    f->add<Spacer>(0, 2);
    app.row(f, "How far back", "Counted back from today.",
            std::make_unique<Segmented>(&app.v_wr_days, std::vector<std::pair<std::string, std::string>>{
                                                            {"30", "30 days"}, {"90", "90 days"}, {"365", "1 year"}, {"0", "All time"}}));
    app.row(f, "Track voice chats",
            "Counts server voice time from now on.",
            std::make_unique<Toggle>(&app.v_wr_voice));
    auto* go = f->add<Button>("Let's go", [this] { toggle(); }, Button::Primary, glyph::PLAY, 46);
    go->margin.t = 20;
    go->align = Align::Fill;

    Card* lb = gate->add<Card>(24);
    lb->margin.t = 14;
    lb->visible = false;
    d->loader = lb;
    d->load_cv = lb->add<Painter>(-1, 190, [this](Canvas& c, RectF rr) { draw_loader(c, rr); });
    d->load_cv->align = Align::Fill;
    auto* t1 = app.label(lb, "Reading your messages\xE2\x80\xA6", F().h2);
    t1->align = Align::Center;
    t1->margin.t = 6;
    d->load_lbl = app.label(lb, "", F().body, Ink(&Theme::muted));
    d->load_lbl->align = Align::Center;
    d->load_lbl->margin.t = 2;
    d->load_eta = app.label(lb, "", F().small, Ink(&Theme::faint));
    d->load_eta->align = Align::Center;
    d->load_eta->margin.t = 2;
    d->load_bar = lb->add<Painter>(-1, 8, [this](Canvas& c, RectF rr) {
        paint_bar(c, rr, {{d->load_frac, hexc("#a855f7")}});
    });
    d->load_bar->align = Align::Fill;
    d->load_bar->margin.t = 16;

    auto* cancel = lb->add<Button>("Cancel", [this] { toggle(); }, Button::Secondary);
    cancel->align = Align::Center;
    cancel->margin.t = 14;
}

void WrappedUi::draw_loader(Canvas& c, RectF r) {
    double now = mono();
    float cx = r.cx(), cy = r.cy();
    struct Ring {
        const char* col;
        float rad, speed, ext;
    };
    static const Ring rings[] = {{"#a855f7", 74, 160, 110}, {"#ec4899", 60, -220, 80}, {"#3b82f6", 46, 300, 140},
                                 {"#22c55e", 32, -380, 60}};
    int j = 0;
    for (auto& ring : rings) {
        Color col = hexc(ring.col);
        c.stroke_ellipse(cx, cy, ring.rad, ring.rad, mix(T().card, col, 0.18f), 6);
        float start = static_cast<float>(std::fmod(now * ring.speed + j * 70, 360.0));
        if (start < 0) start += 360;
        float ext = ring.ext + 30 * static_cast<float>(std::sin(now * 2 + j));
        c.arc(cx, cy, ring.rad, -start - ext, ext, col, 6);
        ++j;
    }
    c.text(std::to_string(static_cast<int>(d->load_frac * 100)) + "%", with_size(F().h1, 18), {r.x, cy - 20, r.w, 40},
           T().text, HAlign::Center, VAlign::Middle);
}

void WrappedUi::page_scan(Box* p) {
    app.header(p, "wr_scan", "Scan", "Count again or delete the results.");
    Card* c = p->add<Card>();
    app.field_block(c, "Discord token", "", &app.v_dc);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    app.row(c, "Period", "Counted back from today.",
            std::make_unique<Segmented>(&app.v_wr_days, std::vector<std::pair<std::string, std::string>>{
                                                            {"30", "30 days"}, {"90", "90 days"}, {"365", "1 year"}, {"0", "All time"}}),
            false);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    d->prog_lbl = app.label(c, "", F().small, Ink(&Theme::muted), true);
    d->bar = c->add<Painter>(-1, 8, [this](Canvas& cc, RectF rr) { paint_bar(cc, rr, {{d->bar_frac, T().accent}}); });
    d->bar->align = Align::Fill;
    d->bar->margin.t = 8;
    Box* r = ui::row(c, 10);
    r->margin.t = 16;
    r->add<Button>("Start / stop scan", [this] { toggle(); }, Button::Primary, glyph::SEARCH);
    r->add<Button>("Replay story", [this] { story(); }, Button::Secondary, glyph::PLAY);
    r->add<Spacer>(0, 0)->flex = 1;
    r->add<Button>("Delete results", [this] { del(); }, Button::Chip);

    app.section(p, "Voice tracking");
    Card* v = p->add<Card>();
    app.row(v, "Track voice chats",
            "Counts server voice time from now on.",
            std::make_unique<Toggle>(&app.v_wr_voice), false);
    d->vc_lbl2 = app.label(v, "", F().small, Ink(&Theme::muted));
    d->vc_lbl2->margin.t = 10;
}

}
