#include "core/stats.h"

#include <algorithm>
#include <vector>

#include "core/paths.h"
#include "core/timeutil.h"

namespace ly {

Json Stats::defaults() {
    Json d = Json::object();
    d["first_used"] = "";
    d["lines_shown"] = 0;
    d["words"] = 0;
    d["chars"] = 0;
    d["updates"] = 0;
    d["share_seconds"] = 0.0;
    d["music_seconds"] = 0.0;
    d["sessions"] = 0;
    d["longest_session"] = 0.0;
    d["songs_played"] = 0;
    d["lyrics_found"] = 0;
    d["lyrics_missing"] = 0;
    d["sources"] = Json::object();
    d["tracks"] = Json::object();
    d["artists"] = Json::object();
    d["last_line"] = "";
    return d;
}

static bool same_kind(const Json& a, const Json& b) {
    if (a.is_number() && b.is_number()) return true;
    return a.type() == b.type();
}

Stats::Stats() {
    data_ = defaults();
    std::string text;
    Json saved;
    if (read_file(stats_path(), text) && Json::try_parse(text, saved) && saved.is_object()) {
        for (auto& [k, v] : data_.items()) {
            const Json* s = saved.find(k);
            if (!s) continue;
            if (same_kind(*s, v)) {
                if (v.is_double() && s->is_int()) v = Json(s->as_num());
                else v = *s;
            }
        }
    }
    if (data_["first_used"].as_str().empty()) {
        data_["first_used"] = today_ymd();
        dirty_ = true;
    }
}

void Stats::add(std::initializer_list<std::pair<const char*, double>> kw) {
    std::lock_guard lk(m_);
    for (auto& [k, v] : kw) {
        Json& cur = data_[k];
        if (cur.is_double() || v != static_cast<double>(static_cast<int64_t>(v))) {
            cur = Json(cur.as_num() + v);
        } else {
            cur = Json(cur.as_int() + static_cast<int64_t>(v));
        }
    }
    dirty_ = true;
}

void Stats::bump(const char* table, const std::string& key) {
    if (key.empty()) return;
    std::lock_guard lk(m_);
    Json& t = data_[table];
    if (!t.is_object()) t = Json::object();
    Json& v = t[key];
    v = Json(v.as_int() + 1);
    if (t.size() > 5000) {
        std::vector<std::pair<int64_t, std::string>> order;
        for (auto& [k, val] : t.items()) order.emplace_back(val.as_int(), k);
        std::stable_sort(order.begin(), order.end(), [](auto& a, auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < 1000 && i < order.size(); ++i) t.erase(order[i].second);
    }
    dirty_ = true;
}

void Stats::set(const char* key, Json value) {
    std::lock_guard lk(m_);
    data_[key] = std::move(value);
    dirty_ = true;
}

void Stats::max(const char* key, double value) {
    std::lock_guard lk(m_);
    if (value > data_[key].as_num()) {
        data_[key] = Json(value);
        dirty_ = true;
    }
}

Json Stats::snapshot() const {
    std::lock_guard lk(m_);
    return data_;
}

void Stats::save(bool force) {
    std::string text;
    {
        std::lock_guard lk(m_);
        if (!(dirty_ || force)) return;
        text = data_.dump(1);
        dirty_ = false;
    }
    write_atomic(stats_path(), text);
}

void Stats::reset() {
    {
        std::lock_guard lk(m_);
        data_ = defaults();
        data_["first_used"] = today_ymd();
    }
    save(true);
}

}
