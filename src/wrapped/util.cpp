#include "wrapped/util.h"

#include <cmath>
#include <cstdio>

#include "core/format.h"
#include "core/timeutil.h"

namespace ly::wrapped {

const char* const WEEKDAYS[7] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};

const StoryTheme STORY_THEMES[8] = {
    {"#1e1b4b", "#7c3aed", "#ec4899"}, {"#022c22", "#059669", "#a3e635"}, {"#0c1445", "#2563eb", "#22d3ee"},
    {"#3b0764", "#c026d3", "#fb7185"}, {"#431407", "#ea580c", "#facc15"}, {"#1c0a0a", "#be123c", "#f472b6"},
    {"#042f2e", "#0d9488", "#5eead4"}, {"#172554", "#4f46e5", "#f472b6"},
};

bool is_msg_type(int64_t t) { return t == 0 || t == 19 || t == 20 || t == 23; }

std::string fmt_num(int64_t n) { return commas(n); }

std::string fmt_hm(double secs_in) {
    int64_t secs = static_cast<int64_t>(secs_in > 0 ? secs_in : 0);
    if (secs < 60) return std::to_string(secs) + " s";
    int64_t m = secs / 60;
    if (m < 60) return std::to_string(m) + " min";
    int64_t h = m / 60;
    m %= 60;
    if (h >= 100) return commas(h) + " h";
    return m ? std::to_string(h) + " h " + std::to_string(m) + " min" : std::to_string(h) + " h";
}

std::string fmt_gap(double secs, bool has) {
    if (!has) return "none";
    char b[32];
    if (secs < 60) return std::to_string(static_cast<int64_t>(secs)) + " s";
    if (secs < 3600) {
        std::snprintf(b, sizeof b, "%.0f min", secs / 60);
        return b;
    }
    std::snprintf(b, sizeof b, "%.1f h", secs / 3600);
    return b;
}

static std::string strip0(std::string s) {
    while (s.size() > 1 && s[0] == '0') s.erase(0, 1);
    return s;
}

std::string fmt_date(double ts) {
    if (!(ts > 0) || std::isnan(ts)) return "none";
    return strip0(local_time_str("%d %b %Y", ts));
}

std::string fmt_date_ymd(const std::string& ymd) {
    int y, m, d;
    if (!parse_ymd(ymd, y, m, d)) return "none";
    static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (m < 1 || m > 12) return "none";
    return std::to_string(d) + " " + mon[m - 1] + " " + std::to_string(y);
}

std::string fmt_pct0(double x) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f", x);
    return b;
}

std::string fmt_f(double x, int decimals) { return commas_f(x, decimals); }

std::string month_abbr(const std::string& ym) {
    static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int y = 0, m = 0;
    if (std::sscanf(ym.c_str(), "%d-%d", &y, &m) == 2 && m >= 1 && m <= 12) return mon[m - 1];
    return ym;
}

std::string day_key(double ts) {
    std::tm t = local_tm(ts);
    char b[16];
    std::snprintf(b, sizeof b, "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    return b;
}

std::pair<int, std::string> longest_streak(const std::set<std::string>& days) {
    std::vector<int64_t> ords;
    for (auto& d : days) {
        int y, m, dd;
        if (parse_ymd(d, y, m, dd)) ords.push_back(days_from_civil(y, m, dd));
    }
    std::sort(ords.begin(), ords.end());
    ords.erase(std::unique(ords.begin(), ords.end()), ords.end());
    int best = 0, run = 0;
    int64_t best_end = 0;
    bool any = false;
    for (size_t i = 0; i < ords.size(); ++i) {
        run = (i && ords[i] == ords[i - 1] + 1) ? run + 1 : 1;
        if (run > best) {
            best = run;
            best_end = ords[i];
            any = true;
        }
    }
    if (!any) return {0, ""};
    return {best, utc_time_str("%Y-%m-%d", static_cast<double>(best_end) * 86400.0)};
}

bool median(std::vector<double> xs, double& out) {
    if (xs.empty()) return false;
    std::sort(xs.begin(), xs.end());
    out = xs[xs.size() / 2];
    return true;
}

double snowflake_time(const std::string& id) {
    if (id.empty()) return 0.0;
    try {
        uint64_t v = std::stoull(id);
        return static_cast<double>((v >> 22) + DISCORD_EPOCH_MS) / 1000.0;
    } catch (...) {
        return 0.0;
    }
}

double snowflake_time(const Json& id) { return snowflake_time(id_of(id)); }

uint64_t snowflake_at(double ts) {
    int64_t ms = static_cast<int64_t>(ts * 1000) - DISCORD_EPOCH_MS;
    return static_cast<uint64_t>(ms > 0 ? ms : 0) << 22;
}

std::string user_label(const Json& u) {
    std::string g = u["global_name"].str();
    if (!g.empty()) return g;
    std::string n = u["username"].str();
    return n.empty() ? "?" : n;
}

std::string id_of(const Json& v) {
    if (v.is_string()) return v.as_str();
    if (v.is_int()) return std::to_string(v.as_int());
    return {};
}

fs::path wrapped_img_dir() {
    auto d = data_dir() / "wrapped_img";
    std::error_code ec;
    fs::create_directories(d, ec);
    return d;
}

Json load_wrapped() {
    std::string text;
    Json d;
    if (!read_file(wrapped_path(), text) || !Json::try_parse(text, d) || !d.is_object() || !d.contains("total"))
        return Json();
    Json v = load_voice();
    auto fix = [&](Json& ch) {
        std::string nm = ch["name"].str();
        if (!nm.empty() && nm != "unknown channel") return;
        std::string id = ch["id"].str();
        std::string k = v["tchans"][id].str();
        if (k.empty()) k = v["chans"][id]["n"].str();
        ch["name"] = k;
    };
    for (auto& ch : d["channels"].arr()) fix(ch);
    for (auto& s : d["servers"].arr())
        for (auto& ch : s["channels"].arr()) fix(ch);
    return d;
}

Json load_voice() {
    std::string text;
    Json d;
    if (read_file(voice_path(), text) && Json::try_parse(text, d) && d.is_object() && d["days"].is_object()) {
        if (!d["sessions"].is_array()) d["sessions"] = Json::array();
        for (const char* k : {"users", "guilds", "chans"})
            if (!d[k].is_object()) d[k] = Json::object();
        return d;
    }
    Json o = Json::object();
    o["v"] = 1;
    o["start"] = Json();
    o["days"] = Json::object();
    o["sessions"] = Json::array();
    o["users"] = Json::object();
    o["guilds"] = Json::object();
    o["chans"] = Json::object();
    return o;
}

void Counter::add(const std::string& k, double v) {
    auto it = idx_.find(k);
    if (it == idx_.end()) {
        idx_[k] = items_.size();
        items_.emplace_back(k, v);
    } else {
        items_[it->second].second += v;
    }
}

double Counter::get(const std::string& k) const {
    auto it = idx_.find(k);
    return it == idx_.end() ? 0 : items_[it->second].second;
}

double Counter::sum() const {
    double s = 0;
    for (auto& kv : items_) s += kv.second;
    return s;
}

std::vector<std::pair<std::string, double>> Counter::most_common(size_t n) const {
    auto v = items_;
    std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
    if (v.size() > n) v.resize(n);
    return v;
}

Json top_list(const Counter& c, size_t n) {
    Json a = Json::array();
    for (auto& [k, v] : c.most_common(n)) {
        Json pair = Json::array();
        pair.push_back(k);
        pair.push_back(static_cast<int64_t>(std::llround(v)));
        a.push_back(std::move(pair));
    }
    return a;
}

}
