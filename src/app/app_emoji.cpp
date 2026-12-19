#include "app/app.h"
#include "core/paths.h"
#include "core/text.h"

namespace ly::app {

void App::load_saved_servers() {
    std::string text;
    Json saved;
    if (!read_file(servers_path(), text) || !Json::try_parse(text, saved) || !saved.is_object()) return;
    for (auto& g : saved["guilds"].arr()) guilds_.push_back(g);
    for (auto& [gid, list] : saved["emojis"].items()) {
        std::vector<Json> v;
        if (list.is_array())
            for (auto& e : list.arr()) v.push_back(e);
        guild_emojis_[gid] = v;
    }
    sel_guild_ = saved["selected"].str();
}

void App::save_servers() {
    Json o = Json::object();
    Json g = Json::array();
    for (auto& x : guilds_) g.push_back(x);
    Json em = Json::object();
    for (auto& [gid, list] : guild_emojis_) {
        Json a = Json::array();
        for (auto& e : list) a.push_back(e);
        em[gid] = a;
    }
    o["guilds"] = g;
    o["emojis"] = em;
    o["selected"] = sel_guild_.empty() ? Json() : Json(sel_guild_);
    write_file(servers_path(), o.dump());
}

void App::load_guilds() {
    std::string token = trim(v_dc.get());
    if (token.empty()) {
        toast("Add your Discord token first.", glyph::WARN);
        show_page_in("settings", "accounts");
        return;
    }
    srv_btn_->update_look("Loading\xE2\x80\xA6", std::nullopt, std::nullopt, false);
    srv_hint_->set_text("Loading your servers\xE2\x80\xA6");
    bg([this, token] {
        std::vector<Json> res;
        std::string err;
        try {
            res = fetch_guilds(token);
        } catch (const std::exception& e) {
            err = e.what();
            if (err.empty()) err = "error";
        }
        post([this, res, err] {
            if (built("status")) srv_btn_->update_look("Refresh servers", std::nullopt, std::nullopt, true);
            if (!err.empty()) {
                if (built("status")) srv_hint_->set_text("Couldn't load servers: " + u8_head(err, 90));
                return;
            }
            guilds_ = res;
            std::set<std::string> ids;
            for (auto& g : res) ids.insert(g.get_str("id"));
            if (!ids.count(sel_guild_)) sel_guild_.clear();
            for (auto it = guild_emojis_.begin(); it != guild_emojis_.end();)
                it = ids.count(it->first) ? std::next(it) : guild_emojis_.erase(it);
            save_servers();
            start_scan(true);
            refresh_guilds();
        });
    });
}

void App::start_scan(bool all) {
    std::string token = trim(v_dc.get());
    if (token.empty() || scanning_) return;
    std::vector<std::string> gids;
    for (auto& g : guilds_) {
        std::string id = g.get_str("id");
        if (all || !guild_emojis_.count(id)) gids.push_back(id);
    }
    if (gids.empty()) return;
    scanning_ = true;
    scan_total_ = static_cast<int>(gids.size());
    scan_done_ = 0;
    bg([this, token, gids] {
        for (auto& gid : gids) {
            std::vector<Json> res;
            std::string err;
            for (int attempt = 0; attempt < 3; ++attempt) {
                err.clear();
                try {
                    res = fetch_guild_emojis(token, gid);
                } catch (const std::exception& e) {
                    err = e.what();
                    if (err.find("rate limit") != std::string::npos && attempt < 2) {
                        sleep_s(3);
                        continue;
                    }
                }
                break;
            }
            post([this, gid, res, err] {
                if (scanning_) ++scan_done_;
                if (!err.empty()) {
                    if (!guild_emojis_.count(gid)) guild_emojis_[gid] = {};
                } else {
                    guild_emojis_[gid] = res;
                }
                if (sel_guild_.empty() && !guild_emojis_[gid].empty()) sel_guild_ = gid;
                if (scan_done_ % 5 == 0) save_servers();
                schedule_redraw(gid == sel_guild_);
            });
            sleep_s(0.35);
        }
        post([this] {
            scanning_ = false;
            save_servers();
            refresh_guilds();
            refresh_emojis();
        });
    });
}

static std::string guild_icon_url(const Json& g) {
    std::string icon = g.get_str("icon");
    return icon.empty() ? "" : "https://cdn.discordapp.com/icons/" + g.get_str("id") + "/" + icon + ".png?size=64";
}

static std::string emoji_url(const Json& e) {
    return "https://cdn.discordapp.com/emojis/" + e.get_str("id") + (e.get_bool("animated") ? ".gif" : ".png") +
           "?size=64";
}

static gfx::Image::Ptr fit_square(const gfx::Image& im, int side) {
    float k = std::min(static_cast<float>(side) / im.w(), static_cast<float>(side) / im.h());
    int w = std::max(1, static_cast<int>(im.w() * k + 0.5f)), h = std::max(1, static_cast<int>(im.h() * k + 0.5f));
    auto small = im.resized(w, h);
    if (!small) return nullptr;
    std::vector<uint32_t> px(static_cast<size_t>(side) * side, 0);
    int ox = (side - w) / 2, oy = (side - h) / 2;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) px[static_cast<size_t>(oy + y) * side + ox + x] = small->pixels()[static_cast<size_t>(y) * w + x];
    return gfx::Image::from_pixels(side, side, std::move(px));
}

gfx::Image::Ptr App::photo(const std::string& url, bool fit) {
    auto it = img_cache_.find(url);
    if (it != img_cache_.end()) return it->second;
    if (img_pending_.count(url)) return nullptr;
    img_pending_.insert(url);
    int side = static_cast<int>(28 * scale() + 0.5f);
    bg([this, url, fit, side] {
        gfx::Image::Ptr out;
        std::string data = fetch_cdn(url);
        if (!data.empty()) {
            if (auto im = gfx::Image::decode(data, 256)) out = fit ? fit_square(*im, side) : im->square()->resized(side, side);
        }
        post([this, url, out] {
            img_pending_.erase(url);
            if (img_cache_.size() > 3000) img_cache_.clear();
            img_cache_[url] = out;
            schedule_redraw(true);
        });
    });
    return nullptr;
}

void App::schedule_redraw(bool emojis) {
    redraw_emojis_ = redraw_emojis_ || emojis;
    if (redraw_pending_) return;
    redraw_pending_ = true;
    after(200, [this] {
        redraw_pending_ = false;
        refresh_guilds();
        if (redraw_emojis_) refresh_emojis();
        redraw_emojis_ = false;
    });
}

void App::refresh_guilds(bool scroll_top) {
    if (!built("status")) return;
    std::string q = lower(trim(v_srv_search.get()));
    std::vector<GridItem> items;
    int with_emoji = 0, shown = 0;
    for (auto& g : guilds_) {
        std::string id = g.get_str("id"), name = g.get_str("name");
        auto e = guild_emojis_.find(id);
        bool has = e != guild_emojis_.end() && !e->second.empty();
        if (has) ++with_emoji;
        if (!has || (!q.empty() && lower(name).find(q) == std::string::npos)) continue;
        ++shown;
        GridItem it;
        it.id = id;
        it.name = name;
        auto words = split_ws(name);
        for (size_t i = 0; i < words.size() && i < 3; ++i) it.text += u8_head(words[i], 1);
        if (it.text.empty()) it.text = "?";
        std::string url = guild_icon_url(g);
        if (!url.empty()) it.img = photo(url, false);
        it.selected = id == sel_guild_;
        items.push_back(std::move(it));
    }
    guild_list_->set_items(std::move(items), !scroll_top);
    std::string hint;
    if (guilds_.empty()) hint = "";
    else if (scanning_)
        hint = "Checking your servers for emoji\xE2\x80\xA6 " + std::to_string(scan_done_) + "/" + std::to_string(scan_total_);
    else if (!q.empty())
        hint = std::to_string(shown) + " of " + std::to_string(with_emoji) + " servers match \xE2\x80\x9C" + q + "\xE2\x80\x9D";
    else
        hint = std::to_string(with_emoji) + " of your " + std::to_string(guilds_.size()) + " servers have custom emoji";
    srv_hint_->set_text(hint);
}

static std::string upper(const std::string& s) {
    std::wstring w = widen(s);
    CharUpperBuffW(w.data(), static_cast<DWORD>(w.size()));
    return narrow(w);
}

void App::refresh_emojis() {
    if (!built("status")) return;
    const Json* g = nullptr;
    for (auto& x : guilds_)
        if (x.get_str("id") == sel_guild_) g = &x;
    if (!g) {
        emo_title_->set_text(guilds_.empty() ? "" : "PICK A SERVER ON THE LEFT");
        emoji_grid_->set_items({});
        return;
    }
    auto it = guild_emojis_.find(sel_guild_);
    std::string gname = upper(g->get_str("name"));
    if (it == guild_emojis_.end()) {
        emo_title_->set_text(gname + "  \xC2\xB7  LOADING\xE2\x80\xA6");
        emoji_grid_->set_items({});
        return;
    }
    std::string cur_id;
    match_custom_emoji(trim(fix_surrogates(v_emoji.get())), nullptr, &cur_id);
    auto& emojis = it->second;
    emo_title_->set_text(emojis.empty() ? gname + "  \xC2\xB7  NO CUSTOM EMOJI"
                                        : gname + "  \xC2\xB7  " + std::to_string(emojis.size()) + " EMOJI");
    std::vector<GridItem> items;
    for (auto& e : emojis) {
        GridItem gi;
        gi.id = e.get_str("id");
        gi.name = e.get_str("name");
        gi.text = u8_head(gi.name, 2);
        gi.dim = !e.get_bool("available", true);
        gi.img = photo(emoji_url(e), true);
        gi.selected = gi.id == cur_id;
        gi.data = e.get_bool("animated") ? "a" : "";
        items.push_back(std::move(gi));
    }
    emoji_grid_->set_items(std::move(items));
}

void App::pick_guild(const GridItem& it) {
    sel_guild_ = it.id;
    refresh_guilds();
    if (!guild_emojis_.count(it.id)) {
        std::string token = trim(v_dc.get());
        if (!token.empty()) {
            std::string gid = it.id;
            bg([this, token, gid] {
                std::vector<Json> res;
                std::string err;
                try {
                    res = fetch_guild_emojis(token, gid);
                } catch (const std::exception& e) {
                    err = e.what();
                }
                post([this, gid, res, err] {
                    if (!err.empty()) {
                        if (!guild_emojis_.count(gid)) guild_emojis_[gid] = {};
                        if (gid == sel_guild_ && built("status"))
                            emo_title_->set_text("COULDN'T LOAD EMOJI: " + upper(u8_head(err, 80)));
                        return;
                    }
                    guild_emojis_[gid] = res;
                    save_servers();
                    schedule_redraw(gid == sel_guild_);
                });
            });
        }
    }
    refresh_emojis();
    save_servers();
}

void App::pick_emoji(const GridItem& it) {
    v_emoji.set("<" + std::string(it.data == "a" ? "a" : "") + ":" + it.name + ":" + it.id + ">");
    refresh_emojis();
    toast("Status emoji set to :" + it.name + ":", glyph::CHECK);
}

void App::hover_emoji(const GridItem* it) {
    std::string base;
    for (auto& g : guilds_) {
        if (g.get_str("id") != sel_guild_) continue;
        auto e = guild_emojis_.find(sel_guild_);
        base = upper(g.get_str("name")) + "  \xC2\xB7  " + std::to_string(e == guild_emojis_.end() ? 0 : e->second.size()) +
               " EMOJI";
    }
    emo_title_->set_text(it ? ":" + it->name + ":" + (it->dim ? "  (unavailable)" : "") : base);
}

}
