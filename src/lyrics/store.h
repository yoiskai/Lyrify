#pragma once
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "core/json.h"
#include "lyrics/lrc.h"

namespace ly {

struct TrackKey {
    std::string artist, title;
    bool operator==(const TrackKey&) const = default;
    std::string str() const { return artist + "\t" + title; }
};

class LyricsStore {
public:
    static constexpr size_t LIMIT = 600;
    LyricsStore();
    std::optional<std::pair<Lines, std::string>> get(const TrackKey& key) const;
    void put(const TrackKey& key, const Lines& lines, const std::string& src, bool sp_tried = false);
    bool sp_tried(const TrackKey& key) const;
    void mark_sp(const TrackKey& key);
    void save();

private:
    mutable std::mutex m_;
    Json items_ = Json::object();
    bool dirty_ = false;
};

}
