#include <cstdlib>

#include "app/app.h"
#include "app/roblox_ui.h"
#include "app/tiktok_ui.h"
#include "app/facebook_ui.h"
#include "app/wrapped_ui.h"
#include "core/app_info.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"

namespace ly::app {

namespace {

std::string app_id(const Config& cfg) {
    if (const char* e = std::getenv("YOIZENTRA_RPC_ID")) return e;
    std::string own = trim(cfg.str("rpc_app_id"));
    return own.empty() ? std::string(DISCORD_RPC_APP_ID) : own;
}

std::string fit(const std::string& s) {
    std::string o = u8_head(s, 120);
    return o.size() < 2 ? std::string() : o;
}

std::string part_name(const std::string& cat) {
    if (cat == "wrapped") return "Discord";
    if (cat == "roblox") return "Roblox Wrapped";
    if (cat == "games") return "Free Games";
    if (cat == "tiktok") return "TikTok";
    if (cat == "settings") return "Settings";
    return "Lyrics";
}

}

void App::rpc_start() {
    rpc_t0_ = unix_now();
    std::string id = app_id(cfg);
    if (!id.empty()) {
        rpc_ = std::make_unique<DiscordRpc>(id);
        if (!std::getenv("YOIZENTRA_OFFLINE"))
            bg([this, id] {
                std::string img;
                try {
                    auto r = net::get(std::string(DISCORD_API) + "/oauth2/applications/" + id + "/assets", {}, 10000);
                    Json a;
                    if (r.ok() && Json::try_parse(r.body, a))
                        for (auto& x : a.arr())
                            if (x["name"].str() == "yoizentra") img = "yoizentra";
                    if (img.empty()) {
                        auto q = net::get(std::string(DISCORD_API) + "/applications/" + id + "/rpc", {}, 10000);
                        Json j;
                        if (q.ok() && Json::try_parse(q.body, j) && !j["icon"].str().empty())
                            img = "https://cdn.discordapp.com/app-icons/" + id + "/" + j["icon"].str() + ".png?size=512";
                    }
                } catch (...) {
                }
                if (!img.empty())
                    post([this, img] {
                        rpc_img_ = img;
                        rpc_tick();
                    });
            });
    }
    rpc_tick();
}

std::pair<std::string, std::string> App::rpc_doing() {
    for (auto st : {wr->rpc_status(), tt->rpc_status(), fb->rpc_status(), rb->rpc_status()})
        if (!st.first.empty()) return st;
    std::string title, artist;
    bool playing = false;
    {
        std::lock_guard lk(state.m);
        title = state.title;
        artist = state.artist;
        playing = state.playing;
    }
    std::string song = title.empty() ? "" : (artist.empty() ? title : title + " \xC2\xB7 " + artist);
    if (running() && !song.empty()) return {"Sharing lyrics on Discord", song};
    if (running()) return {"Sharing lyrics on Discord", "Waiting for a song"};
    if (playing && !song.empty() && category == "songs") return {"Reading lyrics", song};
    std::string where = part_name(category);
    for (auto& p : pages_of(category))
        if (p.key == page_) {
            if (p.label != where) where += " \xC2\xB7 " + p.label;
            break;
        }
    return {"Looking around", "In " + where};
}

void App::rpc_tick() {
    static UINT_PTR job = 0;
    cancel(job);
    job = after(2000, [this] {
        job = 0;
        rpc_tick();
    });
    if (rpc_lbl_) {
        std::string t;
        if (!rpc_) t = "Not set up in this version.";
        else if (!v_rpc.get()) t = "Off.";
        else if (rpc_->connected()) t = rpc_->error().empty() ? "Showing on your Discord profile." : rpc_->error() + ".";
        else t = rpc_->error().empty() ? "Waiting for the Discord app to be open." : rpc_->error() + ".";
        if (rpc_lbl_->text() != t) rpc_lbl_->set_text(t);
    }
    if (!rpc_) return;
    if (!v_rpc.get()) {
        rpc_->set(Json());
        return;
    }
    Json a = Json::object();
    a["type"] = static_cast<int64_t>(0);
    if (v_rpc_detail.get()) {
        auto [what, more] = rpc_doing();
        if (!fit(what).empty()) a["details"] = fit(what);
        if (!fit(more).empty()) a["state"] = fit(more);
    }
    Json ts = Json::object();
    ts["start"] = static_cast<int64_t>(rpc_t0_);
    a["timestamps"] = std::move(ts);
    Json as = Json::object();
    as["large_image"] = rpc_img_;
    as["large_text"] = std::string("Yoizentra ") + APP_VERSION;
    a["assets"] = std::move(as);
    if (v_rpc_btn.get()) {
        Json b = Json::object();
        b["label"] = "Download here";
        b["url"] = DOWNLOAD_URL;
        Json bs = Json::array();
        bs.push_back(std::move(b));
        a["buttons"] = std::move(bs);
    }
    rpc_->set(std::move(a));
}

void App::rpc_section(Box* p) {
    section(p, "Discord");
    Card* c = p->add<Card>();
    row(c, "Show Yoizentra on Discord", "Your profile says you're playing Yoizentra.", std::make_unique<Toggle>(&v_rpc),
        false);
    row(c, "Show what I'm doing", "Like Deleting messages, or the song you're sharing.",
        std::make_unique<Toggle>(&v_rpc_detail));
    row(c, "Download button", "A Download here button that opens Yoizentra on GitHub.", std::make_unique<Toggle>(&v_rpc_btn));
    rpc_lbl_ = label(c, "", F().small, Ink(&Theme::faint));
    rpc_lbl_->margin.t = 12;
    rpc_tick();
}

}
