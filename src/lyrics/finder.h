#pragma once
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>

#include "core/config.h"
#include "lyrics/lrc.h"
#include "lyrics/spotify_client.h"
#include "lyrics/store.h"
#include "media/snap.h"

namespace ly {

class LyricsFinder {
public:
    static constexpr double SP_WAIT = 8.0;
    static constexpr double BLOCK_RETRY = 1800.0;

    using UpgradeFn = std::function<void(const TrackKey&, const Lines&, const std::string&)>;
    struct Found {
        std::optional<Lines> lines;
        std::string src;
        bool trouble = false;
    };

    LyricsFinder(LyricsStore& store, const Config& cfg) : store(store), cfg_(cfg) {}

    std::string state() const;
    std::optional<bool> premium() const;
    int ver() const { return ver_.load(); }
    std::string mode() const;
    std::string refresh();
    bool spotify_on();
    void check(bool force = false);
    std::optional<Lines> spotify(const Snap& snap);
    Found find(const TrackKey& key, const Snap& snap, UpgradeFn on_upgrade);
    void close();

    LyricsStore& store;

private:
    void set_state(const std::string& st);
    void auth_failed(const std::string& msg);
    void block();
    SpotifyClient& client();
    void upgrade(const TrackKey& key, const Snap& snap, UpgradeFn on_upgrade,
                 std::shared_ptr<struct SpJob> job = nullptr);

    const Config& cfg_;
    std::mutex lock_;
    mutable std::mutex st_;
    std::unique_ptr<SpotifyClient> sp_;
    std::optional<std::string> cookie_;
    std::string state_ = "off";
    std::optional<bool> premium_;
    double blocked_until_ = 0.0;
    int fails_ = 0;
    std::atomic<int> ver_{0};
    std::mutex mx_;
    std::map<std::string, double> missing_;
    std::set<std::string> pending_;
};

}
