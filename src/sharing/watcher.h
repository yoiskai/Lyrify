#pragma once
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "core/config.h"
#include "core/sync.h"
#include "lyrics/finder.h"
#include "media/smtc.h"
#include "sharing/state.h"

namespace ly {

class Watcher {
public:
    Watcher(SharedState& state, std::function<bool()> busy, std::function<bool()> hidden, LyricsFinder& finder,
            const Config& cfg)
        : state_(state), busy_(std::move(busy)), hidden_(std::move(hidden)), finder_(finder), cfg_(cfg) {}
    void start();
    void wake() { wake_.set(); }

private:
    void run();
    void publish(const TrackKey& key, const std::optional<Lines>& lines, const std::string& src,
                 const std::string& note);
    void lookup(TrackKey key, Snap snap);

    SharedState& state_;
    std::function<bool()> busy_, hidden_;
    LyricsFinder& finder_;
    const Config& cfg_;
    std::optional<TrackKey> cur_;
    std::mutex retry_m_;
    std::optional<std::pair<TrackKey, double>> retry_;
    std::string clean_key_;
    Event wake_;
};

}
