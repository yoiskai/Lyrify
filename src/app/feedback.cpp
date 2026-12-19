#include <cstdlib>

#include "app/app.h"
#include "core/app_info.h"
#include "core/paths.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"

namespace ly::app {

namespace {

const char* placeholder_for(const std::string& kind) {
    if (kind == "bug") return "What happened, and what did you expect? Which page were you on?";
    if (kind == "idea") return "What would you like Yoizentra to do?";
    return "What do you like, what bugs you, anything at all.";
}

}

void App::page_feedback(Box* p) {
    header(p, "feedback", "Feedback", "Tell us what you think, suggest something, or report a bug. It goes straight to the developer.");
    Card* c = p->add<Card>();
    row(c, "What is it?", "",
        std::make_unique<Segmented>(&v_fbk_kind, std::vector<std::pair<std::string, std::string>>{
                                                     {"feedback", "Feedback"}, {"idea", "Suggestion"}, {"bug", "Bug"}}),
        false);
    auto ta = std::make_unique<TextArea>(&v_fbk_text, 150, 1500);
    ta->placeholder = placeholder_for(v_fbk_kind.get());
    ta->margin.t = 14;
    TextArea* area = ta.get();
    area->subs.push_back(v_fbk_kind.watch([this, area] {
        area->placeholder = placeholder_for(v_fbk_kind.get());
        area->invalidate();
    }));
    fbk_area_ = static_cast<TextArea*>(c->adopt(std::move(ta)));
    {
        auto f = std::make_unique<Field>(&v_fbk_contact, false, 220);
        f->placeholder = "Discord name (optional)";
        Widget* r = row(c, "Want an answer?", "Leave your Discord name and you may get a message back.", std::move(f));
        r->margin.t = 6;
    }
    row(c, "Add app info", "Yoizentra's version and the page you came from. Helps a lot with bugs.", std::make_unique<Toggle>(&v_fbk_info));
    Box* br = ui::row(c, 10);
    br->margin.t = 14;
    br->cross = Align::Center;
    label(br, "Nothing else is sent: no account, no token, no files.", F().small, Ink(&Theme::muted))->flex = 1;
    fbk_send_ = br->add<Button>("Send", [this] { post([this] { send_feedback(); }); }, Button::Primary, "\xEE\x9C\xA4"  , 36, 110);
    if (std::string(FEEDBACK_HOOK).empty()) {
        fbk_send_->update_look(std::nullopt, std::nullopt, std::nullopt, false);
        label(c, "Feedback isn't set up in this build.", F().small, Ink(&Theme::muted))->margin.t = 8;
    }
}

void App::send_feedback() {
    if (page_ != "feedback") fbk_area_ = nullptr, fbk_send_ = nullptr;
    std::string text = trim(v_fbk_text.get());
    if (text.size() < 3) {
        if (fbk_area_) {
            fbk_area_->set_error(true);
            fbk_area_->focus();
        }
        toast("Write a few words first.", glyph::WARN, 3500);
        return;
    }
    if (fbk_sending_) return;
    if (mono() - fbk_last_ < 60) {
        toast("Thanks! Give it a minute before sending another one.", glyph::INFO, 4000);
        return;
    }
    std::string hook = std::getenv("YOIZENTRA_FEEDBACK_HOOK") ? std::getenv("YOIZENTRA_FEEDBACK_HOOK") : FEEDBACK_HOOK;
    if (hook.empty()) return;
    std::string kind = v_fbk_kind.get();
    const char* title = kind == "bug" ? "\xF0\x9F\x90\x9B Bug" : kind == "idea" ? "\xF0\x9F\x92\xA1 Suggestion" : "\xF0\x9F\x92\xAC Feedback";
    int color = kind == "bug" ? 0xEF4444 : kind == "idea" ? 0xF59E0B : 0x5865F2;
    Json embed = Json::object();
    embed["title"] = title;
    embed["description"] = text;
    embed["color"] = static_cast<int64_t>(color);
    Json fields = Json::array();
    auto field = [&](const std::string& n, const std::string& v) {
        Json f = Json::object();
        f["name"] = n;
        f["value"] = v.substr(0, 1000);
        f["inline"] = true;
        fields.push_back(f);
    };
    std::string contact = trim(v_fbk_contact.get());
    if (!contact.empty()) field("From", contact);
    if (v_fbk_info.get()) {
        field("Version", APP_VERSION);
        std::string from = last_page.count(category) ? category + " / " + last_page[category] : category;
        field("Page", from);
    }
    if (!fields.empty()) embed["fields"] = fields;
    Json body = Json::object();
    body["username"] = "Yoizentra feedback";
    Json embeds = Json::array();
    embeds.push_back(embed);
    body["embeds"] = embeds;
    Json am = Json::object();
    am["parse"] = Json::array();
    body["allowed_mentions"] = am;
    fbk_sending_ = true;
    if (fbk_send_) fbk_send_->update_look(std::string("Sending\xE2\x80\xA6"), std::nullopt, std::nullopt, false);
    bg([this, hook, body] {
        int status = 0;
        try {
            status = net::send_json("POST", hook, body, {}, 15000).status;
        } catch (...) {
        }
        post([this, status] {
            fbk_sending_ = false;
            if (page_ != "feedback") fbk_area_ = nullptr, fbk_send_ = nullptr;
            if (fbk_send_) fbk_send_->update_look(std::string("Send"), std::nullopt, std::string("\xEE\x9C\xA4"), true);
            if (status >= 200 && status < 300) {
                fbk_last_ = mono();
                v_fbk_text.set("");
                cfg.set("feedback_sent", true);
                save_now();
                if (fbk_send_) {
                    fbk_send_->update_look(std::string("Sent"), std::nullopt, std::string(glyph::CHECK), true);
                    after(2200, [this] {
                        if (page_ == "feedback" && fbk_send_) fbk_send_->update_look(std::string("Send"), std::nullopt, std::string("\xEE\x9C\xA4"), true);
                    });
                }
                toast("Thanks! Your message was sent.", glyph::CHECK, 4000);
            } else {
                log_line("feedback: send failed, status " + std::to_string(status));
                toast(status == 0 ? "Couldn't send it. Check your internet and try again." : "Couldn't send it right now. Try again in a bit.",
                      glyph::WARN, 5000);
            }
        });
    });
}

class FeedbackNudge : public Widget {
public:
    explicit FeedbackNudge(App& a) : app_(a) {
        go_ = add<Button>("Leave feedback", [this] { app_.post([this] { done(true); }); }, Button::Primary, nullptr, 28, -1,
                          F().small, 8);
        x_ = add<Button>("", [this] { app_.post([this] { done(false); }); }, Button::Ghost, glyph::CLOSE, 28, 28, std::nullopt, 8);
        animate("in", 320, [this](double t) {
            in_ = static_cast<float>(t);
            invalidate();
        });
    }
    void layout(RectF r) override {
        rect = r;
        SizeF gs = go_->measure(300);
        float tw = gfx::measure("Enjoying Yoizentra?", F().bodyb).w;
        float w = 16 + tw + 14 + gs.w + 4 + 28 + 8, h = 44;
        bar_ = {r.r() - w - 20, r.b() - h - 20 + 10 * (1 - in_), w, h};
        go_->layout({bar_.x + 16 + tw + 14, bar_.y + 8, gs.w, 28});
        x_->layout({go_->rect.r() + 4, bar_.y + 8, 28, 28});
    }
    void paint(Canvas& c) override {
        layout(rect);
        c.push_layer(rect, 0, in_);
        c.fill_rrect(bar_, 12, T().card);
        c.stroke_rrect(bar_.inset(0.5f), 11.5f, T().line, 1);
        c.text("Enjoying Yoizentra?", F().bodyb, {bar_.x + 16, bar_.y, bar_.w, bar_.h}, T().text, HAlign::Left, VAlign::Middle);
        paint_kids(c);
        c.pop_layer();
    }

private:
    App& app_;
    Button *go_ = nullptr, *x_ = nullptr;
    RectF bar_;
    float in_ = 0;
    bool closing_ = false;
    void done(bool go) {
        if (closing_) return;
        closing_ = true;
        App* a = &app_;
        a->after(1, [a, go] {
            a->remove_cover();
            if (go) {
                a->last_page["settings"] = "feedback";
                if (a->category == "settings") a->show_page("feedback");
                else a->v_cat.set("settings");
            }
        });
    }
};

void App::show_feedback_nudge() {
    if (has_cover()) return;
    set_cover(std::make_unique<FeedbackNudge>(*this));
}

void App::feedback_nudge_tick() {
    if (std::string(FEEDBACK_HOOK).empty() || cfg.flag("feedback_sent")) return;
    if (!IsWindowVisible(hwnd()) || IsIconic(hwnd())) return;
    int64_t used = cfg.integer("use_minutes") + 1;
    cfg.set("use_minutes", used);
    int64_t shown = cfg.integer("nudges");
    int64_t at = cfg.get("nudge_at").is_null() ? 120 : cfg.integer("nudge_at");
    if (shown >= 3 || used < at || has_cover() || page_ == "feedback") return;
    cfg.set("nudges", shown + 1);
    cfg.set("nudge_at", used + 600);
    save_now();
    show_feedback_nudge();
}

}
