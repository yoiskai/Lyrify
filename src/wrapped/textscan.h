#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"

namespace ly::wrapped {

std::vector<std::string> find_emoji(std::string_view text);
std::string emoji_show(const std::string& e);
std::string emoji_label(const std::string& e);
std::string reaction_key(const Json& emoji);

bool has_laugh(std::string_view text);
bool is_laugh_word(std::u32string_view lower_word);
std::vector<std::string> url_hosts(std::string_view text);
std::string strip_tokens(std::string_view text);
std::vector<std::string> words_of(std::string_view text);
bool all_caps(std::string_view text);

}
