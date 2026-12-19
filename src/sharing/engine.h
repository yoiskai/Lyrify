#pragma once
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "core/config.h"
#include "core/json.h"
#include "core/stats.h"
#include "core/sync.h"
#include "lyrics/finder.h"
#include "media/smtc.h"
#include "sharing/state.h"

namespace ly {

class Engine : public std::enable_shared_from_this<Engine> {
public:
    Engine(std::shared_ptr<const Config> cfg, SharedState& state, Stats& stats, LyricsStore& store, Live& live, LyricsFinder& finder);

    void start();
    void stop() { stop_evt_.set(); }
    bool alive() const { return alive_.load(); }
    bool stopping() const { return stop_evt_.is_set(); }

private:
    void run();
    void main_loop(Smtc& smtc);
    void set_log(const std::string& log);
    Json discord_get();
    bool discord_patch(const Json& custom_status);
    bool push(const std::optional<std::string>& text);
    void show_info(const TrackKey& key);
    void fetch(TrackKey key, Snap snap);
    void upgraded(const TrackKey& key, const Lines& lines, const std::string& src);
    void finish(const TrackKey& key, const Lines& lines, const std::string& src, bool count = true);
    struct CacheEntry {
        bool loading = false;
        LyricsPtr value;
    };
    std::optional<CacheEntry> lyrics_for(const TrackKey& key, const Snap& snap);
    void count(const std::optional<std::string>& sent, const std::string& cur, const std::vector<std::string>& prev);
    void fetch_art(Smtc& smtc, const std::optional<Snap>& snap);

    std::shared_ptr<const Config> cfg_holder_;
    const Config& cfg_;
    SharedState& state_;
    Stats& stats_;
    LyricsStore& store_;
    Live& live_;
    LyricsFinder& finder_;
    std::string token_;
    std::optional<Json> emoji_;
    std::optional<TrackKey> cur_key_;
    std::mutex info_m_;
    std::map<std::string, std::pair<std::string, std::string>> info_;
    std::map<std::string, double> retry_at_;
    std::mutex cache_m_;
    std::map<std::string, CacheEntry> cache_;
    double backoff_until_ = 0.0;
    double rtt_ = 0.25;
    double session_start_ = 0.0;
    Event stop_evt_;
    std::atomic<bool> alive_{false};

};

}
