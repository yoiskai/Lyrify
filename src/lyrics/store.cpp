#include "lyrics/store.h"

#include "core/paths.h"

namespace ly {

LyricsStore::LyricsStore() {
    std::string text;
    Json data;
    if (read_file(lyrics_cache_path(), text) && Json::try_parse(text, data) && data.is_object()) items_ = std::move(data);
}

std::optional<std::pair<Lines, std::string>> LyricsStore::get(const TrackKey& key) const {
    Json it;
    {
        std::lock_guard lk(m_);
        const Json* f = items_.find(key.str());
        if (!f || !f->truthy()) return std::nullopt;
        it = *f;
    }
    const Json& lines = it["lines"];
    if (!lines.is_array()) return std::nullopt;
    Lines out;
    for (auto& l : lines.arr()) {
        if (!l.is_array() || l.size() < 2) return std::nullopt;
        out.push_back({static_cast<int>(l[0].as_int()), l[1].is_string() ? l[1].as_str() : l[1].dump()});
    }
    return std::make_pair(std::move(out), it.get_str("src"));
}

void LyricsStore::put(const TrackKey& key, const Lines& lines, const std::string& src, bool sp_tried) {
    std::lock_guard lk(m_);
    std::string k = key.str();
    items_.erase(k);
    Json entry = Json::object();
    entry["src"] = src;
    Json arr = Json::array();
    for (auto& l : lines) {
        Json pair = Json::array();
        pair.push_back(l.ms);
        pair.push_back(l.text);
        arr.push_back(std::move(pair));
    }
    entry["lines"] = std::move(arr);
    if (sp_tried) entry["sp"] = 1;
    items_[k] = std::move(entry);
    while (items_.size() > LIMIT) items_.erase(items_.items().front().first);
    dirty_ = true;
}

bool LyricsStore::sp_tried(const TrackKey& key) const {
    std::lock_guard lk(m_);
    const Json* f = items_.find(key.str());
    return f && (*f)["sp"].truthy();
}

void LyricsStore::mark_sp(const TrackKey& key) {
    std::lock_guard lk(m_);
    Json* f = items_.find(key.str());
    if (f && f->is_object() && !(*f)["sp"].truthy()) {
        (*f)["sp"] = 1;
        dirty_ = true;
    }
}

void LyricsStore::save() {
    std::string text;
    {
        std::lock_guard lk(m_);
        if (!dirty_) return;
        text = items_.dump();
        dirty_ = false;
    }
    write_atomic(lyrics_cache_path(), text);
}

}
