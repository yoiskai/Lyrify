#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/paths.h"

namespace ly::wrapped {

inline constexpr int64_t DISCORD_EPOCH_MS = 1420070400000LL;
inline constexpr double CONV_GAP = 6 * 3600;
extern const char* const WEEKDAYS[7];

struct StoryTheme {
    const char* dark;
    const char* main;
    const char* glow;
};
extern const StoryTheme STORY_THEMES[8];

bool is_msg_type(int64_t t);

std::string fmt_num(int64_t n);
std::string fmt_hm(double secs);
std::string fmt_gap(double secs, bool has = true);
std::string fmt_date(double ts);
std::string fmt_date_ymd(const std::string& ymd);
std::string fmt_pct0(double x);
std::string fmt_f(double x, int decimals);
std::string month_abbr(const std::string& ym);
std::string day_key(double ts);

std::pair<int, std::string> longest_streak(const std::set<std::string>& days);
bool median(std::vector<double> xs, double& out);

double snowflake_time(const std::string& id);
double snowflake_time(const Json& id);
uint64_t snowflake_at(double ts);

std::string user_label(const Json& u);
std::string id_of(const Json& v);

fs::path wrapped_img_dir();
Json load_wrapped();
Json load_voice();

class Counter {
public:
    void add(const std::string& k, double v = 1);
    double get(const std::string& k) const;
    bool empty() const { return items_.empty(); }
    size_t size() const { return items_.size(); }
    double sum() const;
    std::vector<std::pair<std::string, double>> most_common(size_t n = SIZE_MAX) const;
    const std::vector<std::pair<std::string, double>>& items() const { return items_; }
    void update(const Counter& o) {
        for (auto& [k, v] : o.items_) add(k, v);
    }

private:
    std::unordered_map<std::string, size_t> idx_;
    std::vector<std::pair<std::string, double>> items_;
};

Json top_list(const Counter& c, size_t n);

}
