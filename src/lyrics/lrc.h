#pragma once
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/app_info.h"

namespace ly {

struct LyricLine {
    int ms = 0;
    std::string text;
    bool operator==(const LyricLine&) const = default;
};
using Lines = std::vector<LyricLine>;

struct Prepared {
    std::vector<int> starts;
    std::vector<std::string> texts;
    std::vector<int> ne;
    bool operator==(const Prepared&) const = default;
};
using LyricsPtr = std::shared_ptr<const Prepared>;

Lines parse_lrc(std::string_view text);
std::string clean_line(std::string_view text, bool brackets, bool quotes);
Lines clean_lyrics(const Lines& lines, bool brackets, bool quotes);
LyricsPtr prepare_lyrics(const Lines& lines, bool brackets, bool quotes);

struct Composed {
    std::optional<std::string> text;
    std::string next;
};
Composed compose(const Prepared& p, double t_ms, int n, std::string_view mode, int limit = STATUS_LIMIT);

int bisect_right(const std::vector<int>& v, double x);
int bisect_left(const std::vector<int>& v, double x);

std::string norm(std::string_view s);
std::string first_artist(std::string_view artist);

}
