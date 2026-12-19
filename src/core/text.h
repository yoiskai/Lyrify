#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace ly {

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view utf16);
std::u32string to_u32(std::string_view utf8);
std::string from_u32(std::u32string_view s);
void append_utf8(std::string& out, char32_t cp);

size_t u8len(std::string_view s);
std::string u8_head(std::string_view s, size_t n);

bool is_space(char32_t c);
bool is_alpha(char32_t c);
bool is_digit(char32_t c);
bool is_word(char32_t c);

std::string lower(std::string_view s);
std::string upper(std::string_view s);
std::u32string lower32(std::u32string_view s);
std::string trim(std::string_view s);
std::string trim_chars(std::string_view s, std::u32string_view chars);
std::u32string trim32(std::u32string_view s);
std::string collapse_ws(std::string_view s);
std::vector<std::string> split_ws(std::string_view s);
std::vector<std::string> split(std::string_view s, std::string_view sep);
std::string join(const std::vector<std::string>& parts, std::string_view sep);
std::string replace_all(std::string s, std::string_view from, std::string_view to);
bool is_ascii(std::string_view s);
bool has_word_char(std::string_view s);
bool contains(std::string_view hay, std::string_view needle);
std::string ellipsize(std::string_view s, size_t max_cp);

std::string fix_surrogates(std::string_view s);

}
