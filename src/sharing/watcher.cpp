#include "sharing/watcher.h"

#include <chrono>
#include <cstdlib>
#include <thread>

#include "core/paths.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"

namespace ly {

void Watcher::start() {
    std::thread([this] {
        name_thread("watcher");
        run();
    }).detach();
}

void Watcher::publish(const TrackKey& key, const std::optional<Lines>& lines, const std::string& src,
                      const std::string& note) {
    LyricsPtr value = lines ? prepare_lyrics(*lines, cfg_.flag("hide_brackets"), cfg_.flag("hide_quotes")) : nullptr;
    bool busy = busy_();
    std::lock_guard lk(state_.m);
    if (cur_ && *cur_ == key && !busy)
        put_lyrics(state_, key, value, src, value ? "" : (note.empty() ? "No synced lyrics for this track" : note));
}

void Watcher::lookup(TrackKey key, Snap snap) {
    std::optional<Lines> lines;
    std::string src, note;
    try {
        if (!finder_.store.get(key)) {
            std::lock_guard lk(state_.m);
            if (cur_ && *cur_ == key) put_lyrics(state_, key, nullptr, "", "Loading lyrics\xE2\x80\xA6");
        }
        auto f = finder_.find(key, snap, [this](const TrackKey& k, const Lines& l, const std::string& s) {
            publish(k, l, s, "");
        });
        lines = f.lines;
        src = f.src;
        if (f.trouble) {
            note = "Couldn't reach lyrics servers \xC2\xB7 retrying soon";
            std::lock_guard lk(retry_m_);
            retry_ = std::make_pair(key, mono() + 30);
        }
    } catch (...) {
        note = "Couldn't reach lyrics servers \xC2\xB7 retrying soon";
        std::lock_guard lk(retry_m_);
        retry_ = std::make_pair(key, mono() + 30);
    }
    publish(key, lines, src, note);
}

static void fetch_art(Smtc& smtc, SharedState& st, const std::optional<Snap>& snap) {
    std::string data = snap ? smtc.read_thumb(*snap) : std::string();
    if (!data.empty() || !snap) put_art(st, data.empty() ? nullptr : std::make_shared<const std::string>(data));
}

static void demo_song(SharedState& st, const char* cover) {
    static const char* words[] = {"City lights are fading slow", "Every road I used to know",
                                  "Turn it up and let it play",   "We were never meant to stay",
                                  "Hold the night a little more", "Like we never did before",
                                  "Neon on the window glass",     "Let the quiet moment pass"};
    Lines lines;
    for (int i = 0; i < 24; ++i) lines.push_back({4000 + i * 3200, words[i % 8]});
    std::string art;
    read_file(cover, art);
    put_art(st, art.empty() ? nullptr : std::make_shared<const std::string>(art));
    double start = mono() - 19.5;
    {
        std::lock_guard lk(st.m);
        st.title = "Neon Nights";
        st.artist = "Yoizentra Demo";
        st.dur = 214;
        st.playing = true;
        put_lyrics(st, TrackKey{"Yoizentra Demo", "Neon Nights"}, prepare_lyrics(lines, false, false), "lrclib");
    }
    while (true) {
        {
            std::lock_guard lk(st.m);
            st.pos = mono() - start;
            st.t0 = mono();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

void Watcher::run() {
    if (const char* demo = std::getenv("YOIZENTRA_DEMO_SONG")) demo_song(state_, demo);
    Smtc smtc;
    std::optional<TrackKey> last_key;
    double retry = 0.0;
    while (true) {
        try {
            if (busy_()) {
                last_key.reset();
                wake_.wait(1.0);
                wake_.clear();
                continue;
            }
            std::string clean = std::string(cfg_.flag("hide_brackets") ? "1" : "0") +
                                (cfg_.flag("hide_quotes") ? "1" : "0") + "\t" + cfg_.str("lyrics_source") + "\t" +
                                trim(cfg_.str("sp_dc"));
            if (clean != clean_key_) {
                clean_key_ = clean;
                last_key.reset();
            }
            {
                std::lock_guard lk(retry_m_);
                if (retry_ && mono() >= retry_->second) {
                    if (last_key && retry_->first == *last_key) last_key.reset();
                    retry_.reset();
                }
            }
            std::optional<Snap> snap;
            bool failed = false;
            try {
                snap = smtc.snapshot();
            } catch (...) {
                failed = true;
            }
            double now = mono();
            if (snap && !snap->title.empty()) {
                {
                    std::lock_guard lk(state_.m);
                    state_.title = snap->title;
                    state_.artist = snap->artist;
                    state_.dur = snap->dur;
                    state_.pos = snap->pos;
                    state_.t0 = now;
                    state_.playing = snap->playing;
                }
                TrackKey key{snap->artist, snap->title};
                if (!last_key || !(*last_key == key)) {
                    last_key = key;
                    retry = now + 1.5;
                    {
                        std::lock_guard lk(state_.m);
                        cur_ = key;
                    }
                    std::thread([this, key, s = *snap] {
                        name_thread("lyrics lookup");
                        lookup(key, s);
                    }).detach();
                    fetch_art(smtc, state_, snap);
                } else if (retry > 0 && now >= retry) {
                    retry = 0.0;
                    fetch_art(smtc, state_, snap);
                }
            } else {
                if (last_key || !snap || failed) {
                    {
                        std::lock_guard lk(state_.m);
                        cur_.reset();
                        state_.title = state_.artist = "";
                        state_.dur = state_.pos = 0.0;
                        state_.playing = false;
                        put_lyrics(state_, std::nullopt, nullptr);
                    }
                    put_art(state_, nullptr);
                }
                last_key.reset();
            }
        } catch (...) {
        }
        wake_.wait(hidden_() ? 10.0 : 0.5);
        wake_.clear();
    }
}

}
