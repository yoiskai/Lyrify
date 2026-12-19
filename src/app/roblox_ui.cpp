#include "app/roblox_ui.h"

#include <cmath>
#include <algorithm>

#include "app/wrapped_parts.h"
#include "core/format.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "wrapped/roblox_scan.h"
#include "wrapped/util.h"

namespace ly::app {

using wrapped::ScanMsg;

namespace {

const char* G(char32_t cp) {
    static std::map<char32_t, std::string> cache;
    auto& s = cache[cp];
    if (s.empty()) append_utf8(s, cp);
    return s.c_str();
}

const Color RED = Color::hex("#ef4444");
std::string n(int64_t v) { return wrapped::fmt_num(v); }
std::string rbx(int64_t v) { return "R$ " + wrapped::fmt_num(v); }
int64_t I(const Json& j) { return j.as_int(); }
double D(const Json& j) { return j.as_num(); }

const std::vector<PageDef>& rb_pages() {
    static const std::vector<PageDef> p = {
        {"rb_overview", G(0xE80F), "Overview"}, {"rb_games", G(0xE774), "Games"},
        {"rb_robux", G(0xE8C7), "Robux"},       {"rb_friends", G(0xE716), "Friends"},
        {"rb_profile", G(0xE77B), "Profile"},   {"rb_scan", G(0xE721), "Scan"},
    };
    return p;
}
const std::vector<PageDef>& rb_start() {
    static const std::vector<PageDef> p = {{"rb_start", G(0xE768), "Get started"}};
    return p;
}

std::vector<std::pair<std::string, std::string>> period_months(double since, double now) {
    std::vector<std::pair<std::string, std::string>> out;
    std::tm a = local_tm(since), b = local_tm(now);
    int y = a.tm_year + 1900, m = a.tm_mon + 1;
    int ye = b.tm_year + 1900, me = b.tm_mon + 1;
    for (int guard = 0; guard < 400 && (y < ye || (y == ye && m <= me)); ++guard) {
        char k[16];
        std::snprintf(k, sizeof k, "%04d-%02d", y, m);
        out.emplace_back(k, wrapped::month_abbr(k));
        if (++m > 12) {
            m = 1;
            ++y;
        }
    }
    return out;
}

std::map<std::string, double> as_map(const Json& pairs);

bool series(const Json& pairs, double since, double now, std::vector<double>& vals, std::vector<std::string>& labels) {
    auto months = period_months(std::max(since, 1136073600.0), now);
    auto m = as_map(pairs);
    bool yearly = months.size() > 24;
    for (auto& [k, lbl] : months) {
        double v = m.count(k) ? m[k] : 0;
        std::string y = k.substr(0, 4);
        if (yearly) {
            if (labels.empty() || labels.back() != y) {
                labels.push_back(y);
                vals.push_back(0);
            }
            vals.back() += v;
        } else {
            vals.push_back(v);
            labels.push_back(lbl);
        }
    }
    return yearly;
}

std::map<std::string, double> as_map(const Json& pairs) {
    std::map<std::string, double> m;
    for (auto& x : pairs.arr()) m[x[size_t(0)].str()] = x[size_t(1)].as_num();
    return m;
}

std::string pretty_type(const std::string& t) {
    std::string o;
    for (size_t i = 0; i < t.size(); ++i) {
        char ch = t[i];
        if (i && ch >= 'A' && ch <= 'Z' && t[i - 1] >= 'a' && t[i - 1] <= 'z') {
            o += ' ';
            ch = static_cast<char>(ch - 'A' + 'a');
        }
        o += ch;
    }
    return o;
}

std::string years_of(double created, double now) {
    if (!(created > 0)) return "";
    double y = (now - created) / (365.25 * 86400);
    if (y < 1) return std::to_string(static_cast<int64_t>((now - created) / 86400)) + " days";
    return wrapped::fmt_f(y, 1) + " years";
}

}

void RobloxUi::paint_mark(Canvas& c, RectF r, Color col) {
    D2D1_MATRIX_3X2_F old;
    c.rt()->GetTransform(&old);
    c.rt()->SetTransform(D2D1::Matrix3x2F::Rotation(15.0f, D2D1::Point2F(r.cx(), r.cy())) * old);
    float s = r.w * 0.84f, h = s * 0.3f;
    float x = r.cx() - s / 2, y = r.cy() - s / 2, hx = r.cx() - h / 2, hy = r.cy() - h / 2;
    gfx::ComPtr<ID2D1PathGeometry> geo;
    gfx::ComPtr<ID2D1GeometrySink> sink;
    if (SUCCEEDED(gfx::d2d()->CreatePathGeometry(&geo)) && SUCCEEDED(geo->Open(&sink))) {
        sink->SetFillMode(D2D1_FILL_MODE_ALTERNATE);
        auto square = [&](float x0, float y0, float sz) {
            sink->BeginFigure(D2D1::Point2F(x0, y0), D2D1_FIGURE_BEGIN_FILLED);
            D2D1_POINT_2F pts[] = {D2D1::Point2F(x0 + sz, y0), D2D1::Point2F(x0 + sz, y0 + sz), D2D1::Point2F(x0, y0 + sz)};
            sink->AddLines(pts, 3);
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        };
        square(x, y, s);
        square(hx, hy, h);
        sink->Close();
        c.rt()->FillGeometry(geo.Get(), c.brush(col));
    }
    c.rt()->SetTransform(old);
}

RobloxUi::RobloxUi(App& a) : app(a) {
    Json r = roblox::load_result();
    if (!r.is_null()) res_ = std::make_shared<const Json>(std::move(r));
    for (auto& p : rb_pages()) dirty_.insert(p.key);
}

RobloxUi::~RobloxUi() = default;

bool RobloxUi::running() const { return scan_ && scan_->alive(); }

std::pair<std::string, std::string> RobloxUi::rpc_status() const {
    if (running()) return {"Making Roblox Wrapped", "Reading the account"};
    return {};
}

void RobloxUi::shutdown() {
    if (scan_) scan_->stop();
}

std::vector<PageDef> RobloxUi::menu_pages() const { return rb_pages(); }
std::vector<PageDef> RobloxUi::page_list() const { return res_ && !trim(app.v_rb.get()).empty() ? rb_pages() : rb_start(); }

int RobloxUi::days() const {
    try {
        return app.v_rb_days.get() == "all" ? 0 : std::stoi(app.v_rb_days.get());
    } catch (...) {
        return 365;
    }
}

void RobloxUi::toggle() {
    if (running()) {
        scan_->stop();
        label_ = "Stopping\xE2\x80\xA6";
        return;
    }
    std::string ck = trim(app.v_rb.get());
    if (ck.empty()) {
        app.toast("Log in with Roblox first.", glyph::WARN);
        if (app.category == "roblox") app.show_page(res_ ? "rb_scan" : "rb_start");
        return;
    }
    error_.clear();
    done_ = 0;
    total_ = 1;
    label_ = "Connecting to Roblox\xE2\x80\xA6";
    App* a = &app;
    scan_ = std::make_shared<roblox::RobloxScan>(ck, days(), [a, this](ScanMsg m) { a->post([this, m] { on_msg(m); }); });
    scan_->start();
    app.schedule_tick(50);
}

void RobloxUi::on_msg(const ScanMsg& m) {
    switch (m.kind) {
    case ScanMsg::Progress:
        done_ = m.done;
        total_ = m.total;
        label_ = m.label;
        break;
    case ScanMsg::Done: {
        bool first = !res_;
        res_ = m.result;
        pics_.clear();
        done_ = total_ = 0;
        label_.clear();
        app.last_page["roblox"] = "rb_overview";
        refresh_all();
        if (app.category == "roblox") {
            if (first) {
                app.rebuild_sidebar();
                app.page_.clear();
            }
            app.show_page("rb_overview", false);
        } else {
            app.toast("Your Roblox Wrapped is ready. Open the Roblox tab.", glyph::CHECK, 6000);
        }
        break;
    }
    case ScanMsg::Error:
        error_ = m.error;
        app.toast("Roblox scan failed: " + m.error, glyph::WARN, 6000);
        break;
    case ScanMsg::Stopped:
        done_ = total_ = 0;
        label_.clear();
        app.toast("Scan stopped.", glyph::INFO);
        break;
    }
}

void RobloxUi::del() {
    std::error_code ec;
    fs::remove(roblox::result_path(), ec);
    for (auto& f : fs::directory_iterator(roblox::img_dir(), ec))
        if (f.path().extension() == ".png") fs::remove(f.path(), ec);
    res_.reset();
    pics_.clear();
    app.toast("Roblox results deleted from this PC.", glyph::CHECK);
    app.last_page["roblox"] = "rb_start";
    if (app.category == "roblox") {
        app.rebuild_sidebar();
        app.page_.clear();
        app.show_page("rb_start", false);
    }
}

bool RobloxUi::update_view(bool hidden) {
    bool run = running();
    if (hidden) return false;
    std::string key = std::string("rb") + (run ? "1" : "0") + (res_ ? "1" : "0");
    if (key != app.btn_key_) {
        app.btn_key_ = key;
        if (run) app.btn_->update_look("Stop scan", Button::Danger, "", true);
        else app.btn_->update_look(res_ ? "Scan again" : "Start scan", Button::Primary, "", true);
    }
    float frac = (run && total_) ? std::min(1.0f, static_cast<float>(done_) / total_) : 0.0f;
    std::string log;
    if (run) log = std::to_string(static_cast<int>(frac * 100)) + "%  \xC2\xB7  " + label_;
    else if (!error_.empty()) log = error_;
    else if (res_) log = "Last scan " + ago((*res_)["when"].as_num());
    else log = "Not scanned yet";
    std::string status = run ? "running" : (!error_.empty() ? "error" : "idle");
    app.status_lbl_->set_text(run ? "Scanning\xE2\x80\xA6" : (status == "error" ? "Error" : "Ready"));
    app.log_lbl_->set_text(log);
    if (app.dot_status_ != status || run) {
        app.dot_status_ = status;
        app.dot_->invalidate();
    }
    if (bar_) {
        float f = run ? frac : (res_ ? 1.0f : 0.0f);
        if (f != bar_frac_) {
            bar_frac_ = f;
            bar_->invalidate();
        }
        prog_lbl_->set_text(run ? log : (res_ ? "Done." : "Ready."));
    }
    if (form_ && loader_) {
        std::string mode = run ? "load" : "form";
        if (gate_mode_ != mode) {
            gate_mode_ = mode;
            form_->visible = !run;
            loader_->visible = run;
            app.relayout();
        }
        if (run) {
            load_frac_ = frac;
            load_lbl_->set_text(label_);
            load_cv_->invalidate();
        }
    }
    return run && anim().enabled;
}

void RobloxUi::refresh_all() {
    for (auto& p : rb_pages()) dirty_.insert(p.key);
    if (app.category == "roblox" && dirty_.count(app.page())) render(app.page());
}

void RobloxUi::on_show(const std::string& key) {
    if (dirty_.count(key)) render(key);
}

void RobloxUi::on_theme() {
    for (auto& p : rb_pages()) dirty_.insert(p.key);
    if (app.shell_ && app.category == "roblox" && dirty_.count(app.page())) render(app.page());
}

void RobloxUi::build_page(const std::string& key, Box* p) {
    if (key == "rb_start") return page_start(p);
    if (key == "rb_scan") return page_scan(p);
    struct H {
        const char* key;
        const char* title;
        const char* sub;
    };
    static const H heads[] = {
        {"rb_overview", "Roblox Wrapped", "Your Roblox year in numbers."},
        {"rb_games", "Games", "What you played, when, and your rarest badges."},
        {"rb_robux", "Robux", "What you spent, on what, and where."},
        {"rb_friends", "Friends", "Your friends, and what they're playing right now."},
        {"rb_profile", "Profile", "Your account, groups, limiteds and old names."},
    };
    for (auto& h : heads) {
        if (key != h.key) continue;
        app.header(p, key, h.title, h.sub);
        boxes_[key] = col(p);
        dirty_.insert(key);
        render(key);
        return;
    }
}

void RobloxUi::render(const std::string& key) {
    auto it = boxes_.find(key);
    if (it == boxes_.end() || !app.built(key)) return;
    dirty_.erase(key);
    Box* box = it->second;
    box->clear();
    if (res_) {
        const Json& r = *res_;
        if (key == "rb_overview") fill_overview(box, r);
        else if (key == "rb_games") fill_games(box, r);
        else if (key == "rb_robux") fill_robux(box, r);
        else if (key == "rb_friends") fill_friends(box, r);
        else if (key == "rb_profile") fill_profile(box, r);
    }
    bump_layout_gen();
    app.relayout();
}

gfx::Image::Ptr RobloxUi::pic(const std::string& key, float px_dip) {
    if (!res_) return nullptr;
    std::string f = (*res_)["imgs"][key].str();
    if (f.empty()) return nullptr;
    int px = std::max(8, static_cast<int>(px_dip * app.scale() + 0.5f));
    std::string k = f + "@" + std::to_string(px);
    auto it = pics_.find(k);
    if (it != pics_.end()) return it->second;
    gfx::Image::Ptr out;
    if (auto im = gfx::Image::load_file((roblox::img_dir() / widen(f)).wstring()))
        out = key == "body" ? im : (im->square() ? im->square()->resized(px, px) : nullptr);
    pics_[k] = out;
    return out;
}

Widget* RobloxUi::user_pic(Widget* parent, int64_t id, float px, const std::string& name) {
    return parent->add<Avatar>(px, pic("u:" + std::to_string(id), 96), name, std::to_string(id), 0.5f);
}

Widget* RobloxUi::game_pic(Widget* parent, int64_t id, float px, const std::string& name) {
    return parent->add<Avatar>(px, pic("g:" + std::to_string(id), 96), name, std::to_string(id), 0.22f);
}

void RobloxUi::page_start(Box* p) {
    Box* gate = col(p);
    gate_mode_.clear();
    gate->add<Banner>(210, wrapped::STORY_THEMES[5], [](Canvas& c, RectF r) {
        RectF t{r.x + 30, r.y + 30, 58, 58};
        c.fill_rrect(t, 16, T().card2);
        paint_mark(c, t.inset(14, 14, 14, 14), T().text);
        c.text("Your Roblox Wrapped", with_size(F().h1, 26), {r.x + 30, r.y + 100, r.w - 60, 50}, T().text);
        c.text("The games you played, your rarest badges, every Robux you spent, your friends and more.", F().body,
               {r.x + 30, r.y + 150, r.w - 60, 50}, T().muted, HAlign::Left, VAlign::Top, true);
    });

    Card* f = gate->add<Card>(24);
    f->margin.t = 14;
    form_ = f;
    Box* r = ui::row(f, 14);
    r->cross = Align::Start;
    r->add<Painter>(40, 40, [](Canvas& c, RectF rr) {
        c.fill_rrect(rr, 12, T().card2);
        paint_mark(c, rr.inset(10, 10, 10, 10), T().text);
    });
    Box* tx = col(r);
    tx->flex = 1;
    app.label(tx, "Your Roblox account", F().h2);
    app.label(tx, "Log in, or paste your .ROBLOSECURITY cookie below.", F().small, Ink(&Theme::muted), true)->margin.t = 2;
    r->add<Button>("Log in with Roblox", [this] { app.roblox_login(); }, Button::Primary, "\xEE\xA3\x97", 38, -1,
                   std::nullopt, 12);
    auto* fld = f->add<Field>(&app.v_rb, true);
    fld->fixed_w = -1;
    fld->margin.t = 16;
    f->add<Spacer>(0, 2);
    app.row(f, "How far back", "Counted back from today.",
            std::make_unique<Segmented>(&app.v_rb_days, std::vector<std::pair<std::string, std::string>>{
                                                             {"30", "30 days"}, {"90", "90 days"}, {"365", "1 year"}, {"all", "All time"}}));
    auto* go = f->add<Button>("Let's go", [this] { toggle(); }, Button::Primary, glyph::PLAY, 46);
    go->margin.t = 20;
    go->align = Align::Fill;

    Card* lb = gate->add<Card>(24);
    lb->margin.t = 14;
    lb->visible = false;
    loader_ = lb;
    load_cv_ = lb->add<Painter>(-1, 150, [this](Canvas& c, RectF rr) {
        double t = mono();
        float s = 64;
        RectF m{rr.cx() - s / 2, rr.cy() - s / 2 - 8, s, s};
        D2D1_MATRIX_3X2_F old;
        c.rt()->GetTransform(&old);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Rotation(static_cast<float>(std::fmod(t * 120, 360.0)),
                                                        D2D1::Point2F(m.cx(), m.cy())) * old);
        c.fill_rrect(m, 16, T().card2);
        c.rt()->SetTransform(old);
        paint_mark(c, m.inset(16, 16, 16, 16), T().text);
        c.text(std::to_string(static_cast<int>(load_frac_ * 100)) + "%", with_size(F().h1, 18),
               {rr.x, m.b() + 10, rr.w, 30}, T().text, HAlign::Center, VAlign::Middle);
    });
    load_cv_->align = Align::Fill;
    auto* t1 = app.label(lb, "Reading your Roblox\xE2\x80\xA6", F().h2);
    t1->align = Align::Center;
    load_lbl_ = app.label(lb, "", F().body, Ink(&Theme::muted));
    load_lbl_->align = Align::Center;
    load_lbl_->margin.t = 2;
    auto* bar = lb->add<Painter>(-1, 8, [this](Canvas& c, RectF rr) { paint_bar(c, rr, {{load_frac_, RED}}); });
    bar->align = Align::Fill;
    bar->margin.t = 16;
    auto* cancel = lb->add<Button>("Cancel", [this] { toggle(); }, Button::Secondary);
    cancel->align = Align::Center;
    cancel->margin.t = 14;
}

void RobloxUi::page_scan(Box* p) {
    app.header(p, "rb_scan", "Scan", "Count again or delete the results.");
    Card* c = p->add<Card>();
    Box* top = ui::row(c, 12);
    top->cross = Align::Center;
    app.label(top, "Roblox account", F().bodyb)->flex = 1;
    top->add<Button>("Log in with Roblox", [this] { app.roblox_login(); }, Button::Secondary, "\xEE\xA3\x97", 34);
    auto* f = c->add<Field>(&app.v_rb, true);
    f->fixed_w = -1;
    f->margin.t = 10;
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    app.row(c, "Period", "Counted back from today.",
            std::make_unique<Segmented>(&app.v_rb_days, std::vector<std::pair<std::string, std::string>>{
                                                             {"30", "30 days"}, {"90", "90 days"}, {"365", "1 year"}, {"all", "All time"}}),
            false);
    c->add<Separator>()->margin = Pad(0, 16, 0, 16);
    prog_lbl_ = app.label(c, "", F().small, Ink(&Theme::muted), true);
    bar_ = c->add<Painter>(-1, 8, [this](Canvas& cc, RectF rr) { paint_bar(cc, rr, {{bar_frac_, RED}}); });
    bar_->align = Align::Fill;
    bar_->margin.t = 8;
    Box* r = ui::row(c, 10);
    r->margin.t = 16;
    r->add<Button>("Start / stop scan", [this] { toggle(); }, Button::Primary, glyph::SEARCH);
    r->add<Spacer>(0, 0)->flex = 1;
    r->add<Button>("Delete results", [this] { del(); }, Button::Chip);
}

void RobloxUi::fill_overview(Box* box, const Json& r) {
    const Json& u = r["user"];
    const Json& b = r["badges"];
    const Json& sp = r["robux"];
    double now = D(r["when"]);
    std::string name = u["display"].str(), handle = "@" + u["name"].str();
    std::string since = "Joined " + wrapped::fmt_date(D(u["created"])) + "  \xC2\xB7  " + years_of(D(u["created"]), now) + " on Roblox";
    auto body = pic("body", 200), head = pic("u:" + std::to_string(I(u["id"])), 96);
    bool prem = u["premium"].truthy();
    box->add<Banner>(206, wrapped::STORY_THEMES[5], [=](Canvas& c, RectF rr) {
        float x = rr.x + 30;
        if (head) {
            c.image(*head, {x, rr.y + 30, 64, 64}, 1.0f, 32);
        } else {
            c.fill_rrect({x, rr.y + 30, 64, 64}, 18, T().card2);
            paint_mark(c, {x + 16, rr.y + 46, 32, 32}, T().text);
        }
        if (body) c.image(*body, {rr.r() - 200, rr.y, 190, 190});
        float tw = rr.w - 60 - (body ? 200 : 0);
        c.text(name, with_size(F().h1, 26), {x, rr.y + 104, tw, 36}, T().text,
               HAlign::Left, VAlign::Top, false, true);
        c.text(handle + (prem ? "  \xC2\xB7  Premium" : ""), F().bodyb, {x, rr.y + 146, tw, 22},
               T().muted, HAlign::Left, VAlign::Top, false, true);
        c.text(since, F().small, {x, rr.y + 170, tw, 20}, T().faint, HAlign::Left,
               VAlign::Top, false, true);
    });
    int days = static_cast<int>(I(r["days"]));
    std::string per = days <= 0 ? "all time" : days >= 365 ? "this year" : "in " + std::to_string(days) + " days";
    app.wr->tiles(box, {
        {rbx(I(sp["spent"])), "Robux spent " + per, G(0xE8C7), Color::hex("#f59e0b")},
        {n(I(b["game_count"])), "games you got badges in", G(0xE774), Color::hex("#22c55e")},
        {n(I(b["count"])), "badges earned", G(0xE734), Color::hex("#a855f7")},
        {n(I(b["active_days"])), "days you earned a badge", G(0xE787), Color::hex("#06b6d4")},
        {n(I(r["counts"]["friends"])), "friends", G(0xE716), Color::hex("#3b82f6")},
        {u["robux"].is_null() ? std::string("?") : rbx(I(u["robux"])), "Robux right now", G(0xE8C7), Color::hex("#eab308")},
        {rbx(I(r["limiteds"]["rap"])), "limiteds worth (RAP)", G(0xE7B8), Color::hex("#ec4899")},
        {n(static_cast<int64_t>(r["groups"].size())), "groups", G(0xE902), Color::hex("#64748b")},
    });

    const Json& games = b["games"];
    if (!games.empty()) {
        app.section(box, "Top games");
        Card* c = box->add<Card>();
        int64_t top = std::max<int64_t>(1, I(games[size_t(0)]["badges"]));
        for (size_t i = 0; i < games.size() && i < 5; ++i) {
            const Json& g = games[i];
            int64_t id = I(g["id"]);
            std::string gname = g["name"].str();
            app.wr->rank_row(c, static_cast<int>(i + 1), gname, n(I(g["days"])) + " days", n(I(g["badges"])) + " badges",
                             {{static_cast<float>(D(g["badges"]) / top), VIVID[(i + 1) % VIVID.size()]}},
                             [this, id, gname](Widget* w) { return game_pic(w, id, 40, gname); }, i > 0);
        }
    }
}

void RobloxUi::fill_games(Box* box, const Json& r) {
    const Json& b = r["badges"];
    const Json& games = b["games"];
    app.wr->tiles(box, {
        {n(I(b["game_count"])), "games", G(0xE774), Color::hex("#22c55e")},
        {n(I(b["count"])), "badges earned", G(0xE734), Color::hex("#a855f7")},
        {n(I(b["active_days"])), "days you played", G(0xE787), Color::hex("#06b6d4")},
        {n(I(b["streak"])), "days in a row, best", G(0xE945), Color::hex("#f97316")},
    });
    std::vector<double> vals;
    std::vector<std::string> labels;
    bool yearly = series(b["months"], D(r["since"]), D(r["when"]), vals, labels);
    if (vals.size() > 1) {
        app.section(box, yearly ? "Badges by year" : "Badges by month");
        app.wr->chart(box->add<Card>(), vals, labels, vals.size() > 8 ? 2 : 1);
    }
    if (!games.empty()) {
        app.section(box, "Your games");
        Card* c = box->add<Card>();
        int64_t top = std::max<int64_t>(1, I(games[size_t(0)]["badges"]));
        for (size_t i = 0; i < games.size() && i < 25; ++i) {
            const Json& g = games[i];
            int64_t id = I(g["id"]);
            std::string gname = g["name"].str();
            std::string sub = n(I(g["days"])) + (I(g["days"]) == 1 ? " day" : " days") + "  \xC2\xB7  last " + ago(D(g["last"]));
            app.wr->rank_row(c, static_cast<int>(i + 1), gname, sub, n(I(g["badges"])),
                             {{static_cast<float>(D(g["badges"]) / top), VIVID[(i + 1) % VIVID.size()]}},
                             [this, id, gname](Widget* w) { return game_pic(w, id, 36, gname); }, i > 0);
        }
    } else {
        app.label(box->add<Card>(), "No badges in this period, so there's no game list yet.", F().body, Ink(&Theme::muted));
    }
    if (!b["rarest"].empty()) {
        app.section(box, "Rarest badges");
        std::vector<std::tuple<const char*, Color, std::string>> rows;
        int k = 0;
        for (auto& x : b["rarest"].arr()) {
            rows.emplace_back(G(0xE734), VIVID[k++ % VIVID.size()],
                              x["name"].str() + (x["game"].str().empty() ? "" : "  \xC2\xB7  " + x["game"].str()) + "  \xC2\xB7  " +
                                  wrapped::fmt_f(D(x["rate"]), 2) + "% have it");
        }
        app.wr->lines(box->add<Card>(), rows);
    }
    if (!r["favorites"].empty()) {
        app.section(box, "Favourites");
        Card* c = box->add<Card>();
        int i = 0;
        for (auto& g : r["favorites"].arr()) {
            if (i >= 12) break;
            int64_t id = I(g["id"]);
            std::string gname = g["name"].str();
            app.wr->rank_row(c, i + 1, gname, "", n(I(g["visits"])) + " visits", {},
                             [this, id, gname](Widget* w) { return game_pic(w, id, 32, gname); }, i > 0);
            ++i;
        }
    }
    if (!r["made"].empty()) {
        app.section(box, "Games you made  \xC2\xB7  " + n(I(r["made_visits"])) + " visits");
        Card* c = box->add<Card>();
        int i = 0;
        int64_t top = std::max<int64_t>(1, I(r["made"][size_t(0)]["visits"]));
        for (auto& g : r["made"].arr()) {
            if (i >= 10) break;
            int64_t id = I(g["id"]);
            std::string gname = g["name"].str();
            app.wr->rank_row(c, i + 1, gname, "", n(I(g["visits"])) + " visits",
                             {{static_cast<float>(D(g["visits"]) / top), RED}},
                             [this, id, gname](Widget* w) { return game_pic(w, id, 32, gname); }, i > 0);
            ++i;
        }
    }
}

void RobloxUi::fill_robux(Box* box, const Json& r) {
    const Json& sp = r["robux"];
    app.wr->tiles(box, {
        {rbx(I(sp["spent"])), "spent", G(0xE8C7), Color::hex("#f59e0b")},
        {n(I(sp["count"])), "things bought", G(0xE7BF), Color::hex("#22c55e")},
        {rbx(I(sp["sold"])), "earned from sales", G(0xE825), Color::hex("#3b82f6")},
        {r["user"]["robux"].is_null() ? std::string("?") : rbx(I(r["user"]["robux"])), "Robux right now", G(0xE8C7),
         Color::hex("#eab308")},
    });
    std::vector<double> vals;
    std::vector<std::string> labels;
    bool yearly = series(sp["months"], D(r["since"]), D(r["when"]), vals, labels);
    if (vals.size() > 1 && I(sp["spent"]) > 0) {
        app.section(box, yearly ? "Spent by year" : "Spent by month");
        app.wr->chart(box->add<Card>(), vals, labels, vals.size() > 8 ? 2 : 1);
    }
    if (!sp["items"].empty()) {
        app.section(box, "Biggest purchases");
        Card* c = box->add<Card>();
        int64_t top = std::max<int64_t>(1, I(sp["items"][size_t(0)]["price"]));
        int i = 0;
        for (auto& x : sp["items"].arr()) {
            std::string sub = pretty_type(x["type"].str());
            if (!x["game"].str().empty()) sub += (sub.empty() ? "" : "  \xC2\xB7  ") + x["game"].str();
            app.wr->rank_row(c, i + 1, x["name"].str(), sub, rbx(I(x["price"])),
                             {{static_cast<float>(D(x["price"]) / top), Color::hex("#f59e0b")}}, nullptr, i > 0);
            ++i;
        }
    }
    if (!sp["by_game"].empty()) {
        app.section(box, "Where your Robux went");
        Card* c = box->add<Card>();
        double top = std::max(1.0, D(sp["by_game"][size_t(0)][size_t(1)]));
        int i = 0;
        for (auto& x : sp["by_game"].arr()) {
            app.wr->rank_row(c, i + 1, x[size_t(0)].str(), "", rbx(static_cast<int64_t>(D(x[size_t(1)]))),
                             {{static_cast<float>(D(x[size_t(1)]) / top), VIVID[(i + 1) % VIVID.size()]}}, nullptr, i > 0);
            ++i;
        }
    }
    std::vector<std::tuple<const char*, Color, std::string>> rows;
    for (auto& x : sp["by_type"].arr())
        rows.emplace_back(G(0xE7BF), Color::hex("#22c55e"), pretty_type(x[size_t(0)].str()) + ": " + rbx(static_cast<int64_t>(D(x[size_t(1)]))));
    if (I(sp["free"]) > 0) rows.emplace_back(G(0xE825), Color::hex("#06b6d4"), n(I(sp["free"])) + " free items picked up.");
    if (I(sp["robux_bought"]) > 0)
        rows.emplace_back(G(0xE8C7), Color::hex("#eab308"),
                          "You bought " + rbx(I(sp["robux_bought"])) + " in " + n(I(sp["robux_bought_count"])) +
                              (I(sp["robux_bought_count"]) == 1 ? " purchase." : " purchases."));
    if (!sp["repeat"].empty() && D(sp["repeat"][size_t(0)][size_t(1)]) > 1)
        rows.emplace_back(G(0xE72C), Color::hex("#ec4899"),
                          "Bought the most times: " + sp["repeat"][size_t(0)][size_t(0)].str() + ", " +
                              n(static_cast<int64_t>(D(sp["repeat"][size_t(0)][size_t(1)]))) + " times.");
    const Json& t = sp["totals"];
    if (t.is_object()) {
        std::string fr = t["frame"].str() == "Month" ? "past month" : "past year";
        if (I(t["premiumStipendsTotal"]) > 0)
            rows.emplace_back(G(0xE734), Color::hex("#a855f7"), "Premium gave you " + rbx(I(t["premiumStipendsTotal"])) + " in the " + fr + ".");
        if (I(t["groupPayoutsTotal"]) > 0)
            rows.emplace_back(G(0xE902), Color::hex("#64748b"), "Group payouts: " + rbx(I(t["groupPayoutsTotal"])) + " in the " + fr + ".");
        if (I(t["premiumPayoutsTotal"]) > 0)
            rows.emplace_back(G(0xE774), Color::hex("#22c55e"), "Premium payouts from your games: " + rbx(I(t["premiumPayoutsTotal"])) + ".");
        if (I(t["tradeSystemEarningsTotal"]) > 0)
            rows.emplace_back(G(0xE8AB), Color::hex("#3b82f6"), "Trading earned you " + rbx(I(t["tradeSystemEarningsTotal"])) + ".");
    }
    if (!rows.empty()) {
        app.section(box, "More");
        app.wr->lines(box->add<Card>(), rows);
    }
}

void RobloxUi::fill_friends(Box* box, const Json& r) {
    const Json& c = r["counts"];
    const Json& now = r["now"];
    app.wr->tiles(box, {
        {n(I(c["friends"])), "friends", G(0xE716), Color::hex("#3b82f6")},
        {n(I(c["followers"])), "followers", G(0xE8FA), Color::hex("#ec4899")},
        {n(I(c["following"])), "following", G(0xE8FA), Color::hex("#a855f7")},
        {n(I(now["online"])), "online when scanned", G(0xE8BD), Color::hex("#22c55e")},
    });
    if (!now["games"].empty()) {
        app.section(box, "Your friends were playing");
        Card* card = box->add<Card>();
        int64_t top = std::max<int64_t>(1, I(now["games"][size_t(0)]["friends"]));
        int i = 0;
        for (auto& g : now["games"].arr()) {
            int64_t id = I(g["universe"]);
            std::string gname = g["name"].str();
            app.wr->rank_row(card, i + 1, gname, "", n(I(g["friends"])) + (I(g["friends"]) == 1 ? " friend" : " friends"),
                             {{static_cast<float>(D(g["friends"]) / top), VIVID[(i + 1) % VIVID.size()]}},
                             [this, id, gname](Widget* w) { return game_pic(w, id, 36, gname); }, i > 0);
            ++i;
        }
    }
    static const char* const where[] = {"Offline", "Online", "In a game", "In Studio"};
    const Json& fl = r["friends"];
    if (!fl.empty()) {
        app.section(box, "Friends  \xC2\xB7  " + n(static_cast<int64_t>(fl.size())));
        Card* card = box->add<Card>();
        int i = 0;
        for (auto& f : fl.arr()) {
            if (i >= 60) break;
            if (i) card->add<Separator>()->margin = Pad(0, 8, 0, 8);
            Box* row = ui::row(card, 12);
            row->cross = Align::Center;
            std::string disp = f["display"].str().empty() ? f["name"].str() : f["display"].str();
            user_pic(row, I(f["id"]), 36, disp);
            Box* mid = col(row);
            mid->flex = 1;
            app.label(mid, disp, F().bodyb);
            app.label(mid, "@" + f["name"].str(), F().small, Ink(&Theme::muted));
            int64_t pt = std::clamp<int64_t>(I(f["presence"]), 0, 3);
            std::string st = pt == 2 && !f["game"].str().empty() ? f["game"].str() : where[pt];
            app.label(row, st, F().small, pt ? Ink(Color::hex("#22c55e")) : Ink(&Theme::faint));
            ++i;
        }
    }
    if (I(c["requests"]) > 0) {
        app.section(box, "Waiting for you");
        app.wr->lines(box->add<Card>(), {{G(0xE8FA), Color::hex("#3b82f6"),
                                          n(I(c["requests"])) + " friend requests you haven't answered."}});
    }
}

void RobloxUi::fill_profile(Box* box, const Json& r) {
    const Json& u = r["user"];
    double now = D(r["when"]);
    std::vector<std::tuple<const char*, Color, std::string>> rows;
    rows.emplace_back(G(0xE787), Color::hex("#06b6d4"),
                      "On Roblox since " + wrapped::fmt_date(D(u["created"])) + ", that's " + years_of(D(u["created"]), now) + ".");
    rows.emplace_back(G(0xE734), Color::hex("#a855f7"), u["premium"].truthy() ? "You have Roblox Premium." : "No Premium right now.");
    if (u["verified"].truthy()) rows.emplace_back(G(0xE73E), Color::hex("#3b82f6"), "You have the verified badge.");
    const Json& past = r["past_names"];
    if (!past.empty()) {
        std::vector<std::string> ns;
        for (auto& x : past.arr()) ns.push_back(x.str());
        rows.emplace_back(G(0xE70F), Color::hex("#ec4899"),
                          "Your old names: " + join(ns, ", ") + " (" + n(static_cast<int64_t>(ns.size())) + ").");
    } else {
        rows.emplace_back(G(0xE70F), Color::hex("#ec4899"), "You never changed your username.");
    }
    rows.emplace_back(G(0xE77B), Color::hex("#22c55e"), "Wearing " + n(I(r["wearing"])) + " items on your avatar.");
    if (I(r["trades"]) > 0) rows.emplace_back(G(0xE8AB), Color::hex("#f59e0b"), n(I(r["trades"])) + " trades completed in this period.");
    if (!u["about"].str().empty()) rows.emplace_back(G(0xE8BD), Color::hex("#64748b"), "About: " + u["about"].str());
    app.wr->lines(box->add<Card>(), rows);

    const Json& lim = r["limiteds"];
    if (I(lim["count"]) > 0) {
        app.section(box, "Limiteds  \xC2\xB7  " + n(I(lim["count"])) + "  \xC2\xB7  " + rbx(I(lim["rap"])) + " RAP");
        Card* c = box->add<Card>();
        double top = std::max(1.0, D(lim["top"][size_t(0)][size_t(1)]));
        int i = 0;
        for (auto& x : lim["top"].arr()) {
            app.wr->rank_row(c, i + 1, x[size_t(0)].str(), "", rbx(static_cast<int64_t>(D(x[size_t(1)]))),
                             {{static_cast<float>(D(x[size_t(1)]) / top), Color::hex("#ec4899")}}, nullptr, i > 0);
            ++i;
        }
    }
    const Json& groups = r["groups"];
    if (!groups.empty()) {
        app.section(box, "Groups  \xC2\xB7  " + n(static_cast<int64_t>(groups.size())));
        Card* c = box->add<Card>();
        int i = 0;
        for (auto& g : groups.arr()) {
            if (i >= 25) break;
            int64_t id = I(g["id"]);
            std::string gname = g["name"].str();
            std::string sub = g["role"].str() + (g["owner"].truthy() ? "  \xC2\xB7  owner" : "") +
                              (g["primary"].truthy() ? "  \xC2\xB7  primary" : "");
            app.wr->rank_row(c, i + 1, gname, sub, n(I(g["members"])) + " members", {},
                             [this, id, gname](Widget* w) {
                                 return w->add<Avatar>(32, pic("o:" + std::to_string(id), 96), gname, std::to_string(id), 0.22f);
                             },
                             i > 0);
            ++i;
        }
    }
}

}
