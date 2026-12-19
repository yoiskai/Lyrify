#pragma once
#include <cmath>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "lyrics/lrc.h"
#include "lyrics/store.h"

namespace ly {

struct SharedState {
    std::mutex m;
    std::string status = "idle";
    std::string log, cur, nxt, sent, source;
    std::string title, artist;
    double dur = 0, pos = 0, t0 = 0;
    bool playing = false;
    std::shared_ptr<const std::string> art;
    int art_ver = 0;
    std::optional<TrackKey> lyr_key;
    LyricsPtr lyr;
    std::string lyr_src, lyr_note;
};

struct Live {
    std::atomic<double> shift_ms{std::nan("")};
};

void put_art(SharedState& st, std::shared_ptr<const std::string> data);
void put_lyrics(SharedState& st, std::optional<TrackKey> key, LyricsPtr value, const std::string& src = "",
                const std::string& note = "");

}
