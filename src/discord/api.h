#pragma once
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"

namespace ly {

class AuthError : public std::runtime_error {
public:
    AuthError() : std::runtime_error("Discord rejected the token") {}
    using std::runtime_error::runtime_error;
};

std::string clean_token(std::string_view raw);
std::string refused_text(const std::string& body);

struct DiscordProfile {
    std::string name, username, error;
    std::string avatar;
    std::string avatar_key;
};

std::optional<DiscordProfile> fetch_discord_profile(const std::string& token, const DiscordProfile* known = nullptr);
Json discord_api(const std::string& token, const std::string& path);
std::vector<Json> fetch_guilds(const std::string& token);
std::vector<Json> fetch_guild_emojis(const std::string& token, const std::string& gid);
std::string fetch_cdn(const std::string& url);

std::optional<DiscordProfile> load_profile_cache();
void save_profile_cache(const std::optional<DiscordProfile>& prof);

std::optional<Json> parse_emoji(const std::string& raw);
bool match_custom_emoji(const std::string& s, std::string* name = nullptr, std::string* id = nullptr, bool* animated = nullptr);
const std::vector<std::pair<std::string, std::string>>& emoji_shortcodes();

}
