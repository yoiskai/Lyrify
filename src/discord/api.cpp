#include "discord/api.h"

#include <algorithm>

#include "core/app_info.h"
#include "core/base64.h"
#include "core/paths.h"
#include "core/text.h"
#include "net/http.h"

namespace ly {

std::string clean_token(std::string_view raw) {
    std::string out;
    for (unsigned char ch : raw)
        if (ch > 32 && ch < 127 && ch != '"' && ch != '\'' && ch != '`') out.push_back(static_cast<char>(ch));
    static constexpr std::string_view head = "authorization";
    if (lower(out).rfind(head, 0) == 0) {
        out.erase(0, head.size());
        if (!out.empty() && out.front() == ':') out.erase(0, 1);
    }
    return out;
}

std::string refused_text(const std::string& body) {
    Json j;
    if (!Json::try_parse(body, j) || !j.is_object())
        return "Discord blocked this connection (403). Turn off your VPN or proxy and try again.";
    if (j["code"].as_int(0) == 40002) return "Discord wants you to verify your account. Open Discord and do that first.";
    std::string msg = j.get_str("message");
    return "Discord refused this (403)" + (msg.empty() ? std::string() : ": " + u8_head(msg, 70));
}

static net::Headers auth_headers(const std::string& token) {
    return {{"Authorization", clean_token(token)}, {"User-Agent", BROWSER_UA}};
}

std::optional<DiscordProfile> fetch_discord_profile(const std::string& token_raw, const DiscordProfile* known) {
    std::string token = trim(token_raw);
    if (token.empty()) return std::nullopt;
    auto r = net::get(DISCORD_ME_URL, auth_headers(token), 10000);
    DiscordProfile out;
    if (r.status == 401) {
        out.error = "Discord rejected the token";
        return out;
    }
    if (r.status == 403) throw net::NetError(refused_text(r.body));
    if (r.status >= 400) throw net::NetError("Discord returned HTTP " + std::to_string(r.status));
    Json me = r.json();
    std::string username = me.get_str("username");
    std::string disc = me.get_str("discriminator", "0");
    if (disc != "0" && disc != "0000" && !disc.empty()) username += "#" + disc;
    out.name = me.get_str("global_name");
    if (out.name.empty()) out.name = me.get_str("username");
    out.username = username;
    std::string avatar = me.get_str("avatar"), id = me.get_str("id");
    out.avatar_key = id + "/" + avatar;
    if (known && known->avatar_key == out.avatar_key && !known->avatar.empty()) {
        out.avatar = known->avatar;
        return out;
    }
    std::string url;
    if (!avatar.empty() && !id.empty()) {
        url = "https://cdn.discordapp.com/avatars/" + id + "/" + avatar + ".png?size=128";
    } else if (!id.empty()) {
        uint64_t v = 0;
        try {
            v = std::stoull(id);
        } catch (...) {
        }
        url = "https://cdn.discordapp.com/embed/avatars/" + std::to_string((v >> 22) % 6) + ".png";
    }
    for (int tries = 0; tries < 3 && !url.empty() && out.avatar.empty(); ++tries) {
        try {
            auto a = net::get(url, {{"User-Agent", BROWSER_UA}}, 10000);
            if (a.status == 200 && !a.body.empty()) out.avatar = a.body;
        } catch (...) {
        }
    }
    if (out.avatar.empty() && known) out.avatar = known->avatar;
    return out;
}

Json discord_api(const std::string& token, const std::string& path) {
    auto r = net::get(std::string(DISCORD_API) + path, auth_headers(token), 10000);
    if (r.status == 401) throw AuthError("Discord rejected the token");
    if (r.status == 403) throw std::runtime_error(refused_text(r.body));
    if (r.status == 429) throw std::runtime_error("Discord rate limit - try again in a moment");
    if (r.status >= 400) throw std::runtime_error("Discord returned HTTP " + std::to_string(r.status));
    return r.json();
}

std::vector<Json> fetch_guilds(const std::string& token) {
    std::vector<Json> out;
    std::string after;
    for (int page = 0; page < 10; ++page) {
        Json data = discord_api(token, "/users/@me/guilds?limit=200" + (after.empty() ? "" : "&after=" + after));
        for (auto& g : data.arr()) {
            Json o = Json::object();
            o["id"] = g.get_str("id");
            o["name"] = g.get_str("name");
            o["icon"] = g["icon"].str("");
            out.push_back(std::move(o));
        }
        if (data.size() < 200) break;
        after = data.arr().back().get_str("id");
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Json& a, const Json& b) { return lower(a.get_str("name")) < lower(b.get_str("name")); });
    return out;
}

std::vector<Json> fetch_guild_emojis(const std::string& token, const std::string& gid) {
    Json data = discord_api(token, "/guilds/" + gid + "/emojis");
    std::vector<Json> out;
    for (auto& e : data.arr()) {
        if (e.get_str("id").empty()) continue;
        Json o = Json::object();
        o["id"] = e.get_str("id");
        std::string name = e.get_str("name");
        o["name"] = name.empty() ? "emoji" : name;
        o["animated"] = e["animated"].truthy();
        o["available"] = !(e["available"].is_bool() && !e["available"].as_bool());
        out.push_back(std::move(o));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Json& a, const Json& b) { return lower(a.get_str("name")) < lower(b.get_str("name")); });
    return out;
}

std::string fetch_cdn(const std::string& url) {
    auto r = net::get(url, {{"User-Agent", BROWSER_UA}}, 10000);
    return r.status == 200 ? r.body : std::string();
}

std::optional<DiscordProfile> load_profile_cache() {
    std::string text;
    Json d;
    if (!read_file(profile_cache_path(), text) || !Json::try_parse(text, d) || !d.is_object()) return std::nullopt;
    DiscordProfile p;
    p.name = d.get_str("name");
    p.username = d.get_str("username");
    std::string av = d.get_str("avatar");
    if (!av.empty()) p.avatar = base64_decode(av);
    p.avatar_key = d.get_str("avatar_key");
    return p;
}

void save_profile_cache(const std::optional<DiscordProfile>& prof) {
    auto path = profile_cache_path();
    std::error_code ec;
    if (!prof || !prof->error.empty()) {
        fs::remove(path, ec);
        return;
    }
    Json d = Json::object();
    d["name"] = prof->name;
    d["username"] = prof->username;
    d["avatar"] = prof->avatar.empty() ? std::string() : base64_encode(prof->avatar);
    d["avatar_key"] = prof->avatar_key;
    write_file(path, d.dump());
}

const std::vector<std::pair<std::string, std::string>>& emoji_shortcodes() {
    static const std::vector<std::pair<std::string, std::string>> s = {
        {"musical_note", "\U0001F3B5"}, {"notes", "\U0001F3B6"},     {"headphones", "\U0001F3A7"},
        {"microphone", "\U0001F3A4"},   {"guitar", "\U0001F3B8"},    {"violin", "\U0001F3BB"},
        {"trumpet", "\U0001F3BA"},      {"saxophone", "\U0001F3B7"}, {"drum", "\U0001F941"},
        {"radio", "\U0001F4FB"},        {"cd", "\U0001F4BF"},        {"fire", "\U0001F525"},
        {"sparkles", "✨"},         {"heart", "❤️"},   {"star", "⭐"},
        {"moon", "\U0001F319"},         {"eyes", "\U0001F440"},
    };
    return s;
}

static bool all_word(const std::u32string& s) {
    for (char32_t c : s)
        if (!is_word(c)) return false;
    return true;
}

bool match_custom_emoji(const std::string& s, std::string* name, std::string* id, bool* animated) {
    std::u32string u = to_u32(s);
    if (u.size() < 4 || u.front() != U'<' || u.back() != U'>') return false;
    size_t p = 1;
    bool anim = false;
    if (p < u.size() && u[p] == U'a') {
        anim = true;
        ++p;
    }
    if (p >= u.size() || u[p] != U':') {
        return false;
    }
    ++p;
    size_t c2 = u.find(U':', p);
    if (c2 == std::u32string::npos) return false;
    std::u32string nm = u.substr(p, c2 - p);
    std::u32string digits = u.substr(c2 + 1, u.size() - 1 - (c2 + 1));
    if (nm.size() < 2 || nm.size() > 32 || !all_word(nm)) return false;
    if (digits.size() < 15 || digits.size() > 25) return false;
    for (char32_t c : digits)
        if (c < U'0' || c > U'9') return false;
    if (name) *name = from_u32(nm);
    if (id) *id = from_u32(digits);
    if (animated) *animated = anim;
    return true;
}

std::optional<Json> parse_emoji(const std::string& raw) {
    std::string s = trim(fix_surrogates(raw));
    if (s.empty()) return std::nullopt;
    std::string name, id;
    if (match_custom_emoji(s, &name, &id)) {
        Json o = Json::object();
        o["emoji_name"] = name;
        o["emoji_id"] = id;
        return o;
    }
    std::u32string u = to_u32(s);
    if (u.size() >= 3 && u.front() == U':' && u.back() == U':') {
        std::u32string inner = u.substr(1, u.size() - 2);
        if (!inner.empty() && all_word(inner)) {
            std::string key = lower(from_u32(inner));
            for (auto& [k, v] : emoji_shortcodes()) {
                if (k == key) {
                    Json o = Json::object();
                    o["emoji_name"] = v;
                    return o;
                }
            }
        }
    }
    if (is_ascii(s))
        throw std::invalid_argument(
            "Paste an emoji (Win + .), type a shortcode like :headphones:, "
            "or use a server emoji in the form <:name:ID>. Plain text won't work.");
    Json o = Json::object();
    o["emoji_name"] = u8_head(s, 16);
    return o;
}

}
