#include "core/config.h"

#include "core/paths.h"

namespace ly {

Json Config::defaults() {
    Json d = Json::object();
    d["sp_dc"] = "";
    d["discord_token"] = "";
    d["interval"] = 3;
    d["shift_ms"] = 0;
    d["lines"] = 2;
    d["mode"] = "blocks";
    d["clear_on_pause"] = true;
    d["fallback"] = true;
    d["hide_brackets"] = false;
    d["hide_quotes"] = false;
    d["lyrics_source"] = "auto";
    d["emoji"] = "\xF0\x9F\x8E\xB5";
    d["theme"] = "dark";
    d["accent"] = "mono";
    d["animations"] = true;
    d["intro"] = true;
    d["intro_sound"] = true;
    d["rpc"] = true;
    d["rpc_detail"] = true;
    d["rpc_button"] = true;
    d["intro_seen"] = false;
    d["tutorial_seen"] = false;
    d["glass"] = true;
    d["close_to_tray"] = true;
    d["auto_share"] = false;
    d["incognito"] = false;
    d["overlay"] = false;
    d["overlay_size"] = 22;
    d["overlay_next"] = true;
    d["overlay_pos"] = "";
    d["window"] = "";
    d["zoomed"] = false;
    d["page"] = "now";
    d["stats_view"] = "original";
    d["category"] = "songs";
    d["wr_page"] = "wr_overview";
    d["wr_days"] = 365;
    Json hidden = Json::array();
    d["wr_hidden"] = hidden;
    d["menu_hidden"] = Json::array();
    d["wr_voice"] = true;
    d["bg_color"] = "#09090b";
    d["glass_opacity"] = 60;
    d["glass_blur"] = true;
    d["roblox_cookie"] = "";
    d["rb_page"] = "rb_overview";
    d["rb_days"] = 365;
    d["gm_auto"] = true;
    d["gm_steam"] = true;
    d["gm_epic"] = true;
    d["gm_dlc"] = true;
    d["gm_epic_app"] = true;
    d["gm_ping"] = false;
    d["gm_hours"] = 6;
    d["gm_webhook"] = "";
    return d;
}

void Config::load() {
    Json cfg = defaults();
    std::string text;
    Json saved;
    if (read_file(config_path(), text) && Json::try_parse(text, saved) && saved.is_object()) {
        for (auto& [k, v] : saved.items()) cfg[k] = v;
        if (cfg["emoji"].is_bool())
            cfg["emoji"] = cfg["emoji"].as_bool() ? defaults()["emoji"] : Json("");
    }
    std::lock_guard lk(m_);
    data_ = std::move(cfg);
}

void Config::save() const {
    std::string text;
    {
        std::lock_guard lk(m_);
        text = data_.dump(2);
    }
    write_file(config_path(), text);
}

Json Config::get(std::string_view key) const {
    std::lock_guard lk(m_);
    return data_[key];
}
std::string Config::str(std::string_view key) const {
    std::lock_guard lk(m_);
    return data_[key].str();
}
bool Config::flag(std::string_view key) const {
    std::lock_guard lk(m_);
    return data_[key].truthy();
}
double Config::num(std::string_view key) const {
    std::lock_guard lk(m_);
    return data_[key].as_num();
}
int64_t Config::integer(std::string_view key) const {
    std::lock_guard lk(m_);
    return data_[key].as_int();
}
void Config::assign(const Json& data) {
    std::lock_guard lk(m_);
    data_ = data;
}

void Config::set(std::string_view key, Json v) {
    std::lock_guard lk(m_);
    data_[key] = std::move(v);
}
Json Config::snapshot() const {
    std::lock_guard lk(m_);
    return data_;
}

}
