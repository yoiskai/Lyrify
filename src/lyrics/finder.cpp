#include "lyrics/finder.h"

#include <thread>
#include <vector>

#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "lyrics/lrclib.h"

namespace ly {

struct SpJob {
    Box<std::optional<Lines>> box;
};

namespace {

struct LrJob {
    Box<std::optional<Lines>> box;
    std::atomic<bool> err{false};
};

std::vector<std::unique_ptr<SpotifyClient>> g_stale;

const SpTrack* pick_track(const std::vector<SpTrack>& tracks, const std::string& title, const std::string& artist,
                          int64_t dur_ms) {
    std::string nt = norm(title), na = norm(first_artist(artist));
    const SpTrack* best = nullptr;
    int best_score = 0;
    for (auto& t : tracks) {
        std::string nn = norm(t.name);
        int score;
        if (nn == nt) score = 3;
        else if (!nt.empty() && !nn.empty() && (contains(nn, nt) || contains(nt, nn))) score = 1;
        else continue;
        std::vector<std::string> names;
        for (auto& a : t.artists) names.push_back(norm(a));
        if (!na.empty() && contains(join(names, " "), na)) score += 2;
        if (dur_ms) {
            int64_t diff = std::llabs(t.duration_ms - dur_ms);
            if (diff <= 3000) score += 2;
            else if (diff > 10000) score -= 2;
        }
        if (score > best_score) {
            best = &t;
            best_score = score;
        }
    }
    return best_score >= 4 ? best : nullptr;
}

bool has_lines(const std::optional<std::optional<Lines>>& v) { return v && *v && !(*v)->empty(); }

}

std::string LyricsFinder::state() const {
    std::lock_guard lk(st_);
    return state_;
}

std::optional<bool> LyricsFinder::premium() const {
    std::lock_guard lk(st_);
    return premium_;
}

void LyricsFinder::set_state(const std::string& st) {
    std::lock_guard lk(st_);
    if (st != state_) {
        state_ = st;
        ++ver_;
    }
}

std::string LyricsFinder::mode() const {
    std::string m = cfg_.str("lyrics_source");
    return (m == "auto" || m == "lrclib") ? m : "auto";
}

std::string LyricsFinder::refresh() {
    std::string cookie = trim(cfg_.str("sp_dc"));
    std::lock_guard lk(st_);
    if (!cookie_ || cookie != *cookie_) {
        if (sp_) g_stale.push_back(std::move(sp_));
        cookie_ = cookie;
        premium_.reset();
        fails_ = 0;
        blocked_until_ = 0.0;
        std::string st = cookie.empty() ? "off" : "checking";
        if (st != state_) state_ = st;
        ver_ += 2;
    }
    return cookie;
}

bool LyricsFinder::spotify_on() {
    refresh();
    if (mode() != "auto") return false;
    std::lock_guard lk(st_);
    if (state_ == "off" || state_ == "nolib" || state_ == "expired" || state_ == "outdated") return false;
    if (state_ == "blocked") {
        if (mono() < blocked_until_) return false;
        state_ = "checking";
        ++ver_;
    }
    return true;
}

void LyricsFinder::auth_failed(const std::string& msg) {
    set_state(contains(lower(msg), "rotated") ? "outdated" : "expired");
}

void LyricsFinder::block() {
    {
        std::lock_guard lk(st_);
        blocked_until_ = mono() + BLOCK_RETRY;
    }
    set_state("blocked");
}

SpotifyClient& LyricsFinder::client() {
    std::lock_guard lk(st_);
    g_stale.clear();
    if (!sp_) sp_ = std::make_unique<SpotifyClient>(cookie_.value_or(""));
    return *sp_;
}

void LyricsFinder::close() {
    std::lock_guard big(lock_);
    std::lock_guard lk(st_);
    sp_.reset();
    g_stale.clear();
}

void LyricsFinder::check(bool force) {
    std::lock_guard big(lock_);
    if (refresh().empty()) return;
    if (force) {
        {
            std::lock_guard lk(st_);
            blocked_until_ = 0.0;
            fails_ = 0;
        }
        set_state("checking");
    } else if (state() == "expired") {
        return;
    }
    try {
        bool p = client().is_premium();
        {
            std::lock_guard lk(st_);
            premium_ = p;
        }
        ++ver_;
        if (state() == "checking") set_state("ok");
    } catch (const SpAuthError& e) {
        auth_failed(e.what());
    } catch (...) {
    }
}

std::optional<Lines> LyricsFinder::spotify(const Snap& snap) {
    SpLyrics ly;
    {
        std::lock_guard big(lock_);
        if (!spotify_on()) return std::nullopt;
        try {
            SpotifyClient& sp = client();
            if (!premium()) {
                try {
                    bool p = sp.is_premium();
                    {
                        std::lock_guard lk(st_);
                        premium_ = p;
                    }
                    ++ver_;
                } catch (const SpAuthError&) {
                    throw;
                } catch (...) {
                }
            }
            auto res = sp.search(snap.title + " " + first_artist(snap.artist), 8);
            const SpTrack* track = pick_track(res, snap.title, snap.artist, static_cast<int64_t>(snap.dur * 1000));
            if (!track) return Lines{};
            ly = sp.get_lyrics(track->id);
        } catch (const SpNotFound&) {
            {
                std::lock_guard lk(st_);
                fails_ = 0;
            }
            set_state("ok");
            return Lines{};
        } catch (const SpAuthError& e) {
            if (premium() == false && !contains(lower(e.what()), "rotated")) block();
            else auth_failed(e.what());
            return std::nullopt;
        } catch (const std::exception& e) {
            bool count;
            {
                std::lock_guard lk(st_);
                count = contains(e.what(), "403") || premium_ == false;
                if (count) ++fails_;
            }
            if (count) {
                int f;
                {
                    std::lock_guard lk(st_);
                    f = fails_;
                }
                if (f >= 2) block();
            }
            return std::nullopt;
        }
        {
            std::lock_guard lk(st_);
            fails_ = 0;
        }
        set_state("ok");
    }
    if (ly.sync_type != "LINE_SYNCED") return Lines{};
    return ly.lines;
}

void LyricsFinder::upgrade(const TrackKey& key, const Snap& snap, UpgradeFn on_upgrade, std::shared_ptr<SpJob> job) {
    {
        std::lock_guard lk(mx_);
        if (pending_.count(key.str())) return;
        pending_.insert(key.str());
    }
    std::thread([this, key, snap, on_upgrade, job] {
        name_thread("lyrics spotify");
        try {
            std::optional<Lines> got;
            if (job) {
                job->box.wait(25.0);
                auto v = job->box.value();
                if (v) got = *v;
            } else {
                got = spotify(snap);
            }
            if (got && !got->empty()) {
                store.put(key, *got, "Spotify");
                if (on_upgrade) on_upgrade(key, *got, "Spotify");
            } else if (got && got->empty() && (!job || job->box.done())) {
                store.mark_sp(key);
            }
        } catch (...) {
        }
        std::lock_guard lk(mx_);
        pending_.erase(key.str());
    }).detach();
}

LyricsFinder::Found LyricsFinder::find(const TrackKey& key, const Snap& snap, UpgradeFn on_upgrade) {
    double now = mono();
    auto saved = store.get(key);
    bool use_sp = spotify_on();
    if (saved) {
        if (use_sp && saved->second != "Spotify" && !store.sp_tried(key))
            upgrade(key, snap, on_upgrade);
        return {saved->first, saved->second, false};
    }
    {
        std::lock_guard lk(mx_);
        auto it = missing_.find(key.str());
        if (it != missing_.end() && now < it->second) return {std::nullopt, "", false};
    }
    std::shared_ptr<SpJob> sp;
    if (use_sp) {
        sp = std::make_shared<SpJob>();
        std::thread([this, sp, snap] {
            name_thread("lyrics spotify");
            try {
                sp->box.put(spotify(snap));
            } catch (...) {
                sp->box.put(std::nullopt);
            }
        }).detach();
    }
    auto lr = std::make_shared<LrJob>();
    std::thread([lr, snap] {
        name_thread("lyrics lrclib");
        try {
            lr->box.put(lrclib_lyrics(snap.title, snap.artist, snap.album, snap.dur));
        } catch (...) {
            lr->err = true;
            lr->box.finish();
        }
    }).detach();

    if (sp) {
        sp->box.wait(SP_WAIT);
        auto v = sp->box.value();
        if (has_lines(v)) {
            store.put(key, **v, "Spotify");
            return {**v, "Spotify", false};
        }
    }
    lr->box.wait(12.0);
    auto lv = lr->box.value();
    bool sp_none = false;
    if (sp && sp->box.done()) {
        auto v = sp->box.value();
        sp_none = v && *v && (*v)->empty();
    }
    if (has_lines(lv)) {
        store.put(key, **lv, "LRCLIB", sp_none);
        if (sp && !sp->box.done()) upgrade(key, snap, on_upgrade, sp);
        return {**lv, "LRCLIB", false};
    }
    if (sp && !sp->box.done()) {
        sp->box.wait(6.0);
        auto v = sp->box.value();
        if (has_lines(v)) {
            store.put(key, **v, "Spotify");
            return {**v, "Spotify", false};
        }
    }
    bool trouble = lr->err || !lr->box.done();
    if (!trouble) {
        std::lock_guard lk(mx_);
        missing_[key.str()] = now + 600;
    }
    return {std::nullopt, "", trouble};
}

}
