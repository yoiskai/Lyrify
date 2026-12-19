#include "sharing/engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/app_info.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "net/http.h"

namespace ly {

Engine::Engine(std::shared_ptr<const Config> cfgp, SharedState& state, Stats& stats, LyricsStore& store, Live& live,
               LyricsFinder& finder)
    : cfg_holder_(std::move(cfgp)), cfg_(*cfg_holder_), state_(state), stats_(stats), store_(store), live_(live), finder_(finder) {
    token_ = clean_token(cfg_.str("discord_token"));
    try {
        emoji_ = parse_emoji(cfg_.str("emoji"));
    } catch (...) {
        emoji_.reset();
    }
}

void Engine::start() {
    alive_ = true;
    std::thread([self = shared_from_this()] {
        name_thread("sharing");
        try {
            self->run();
        } catch (...) {
        }
        self->alive_ = false;
    }).detach();
}

void Engine::set_log(const std::string& log) {
    std::lock_guard lk(state_.m);
    state_.log = log;
}

Json Engine::discord_get() {
    auto r = net::get(DISCORD_SETTINGS_URL, {{"Authorization", token_}, {"User-Agent", BROWSER_UA}}, 10000);
    if (r.status == 401) throw AuthError();
    if (r.status == 403) throw std::runtime_error(refused_text(r.body));
    if (r.status >= 400) throw std::runtime_error("HTTP " + std::to_string(r.status));
    return r.json()["custom_status"];
}

bool Engine::discord_patch(const Json& custom_status) {
    if (mono() < backoff_until_) return false;
    double t0 = mono();
    Json body = Json::object();
    body["custom_status"] = custom_status;
    net::Response r;
    try {
        r = net::send_json("PATCH", DISCORD_SETTINGS_URL, body, {{"Authorization", token_}, {"User-Agent", BROWSER_UA}},
                           10000);
    } catch (const net::NetError& e) {
        set_log(std::string("Discord: ") + u8_head(e.what(), 90) + " \xC2\xB7 retrying");
        return false;
    }
    if (r.status == 200) {
        double dt = mono() - t0;
        rtt_ = std::min(1.5, std::max(0.05, 0.7 * rtt_ + 0.3 * dt));
        return true;
    }
    if (r.status == 429) {
        double wait = 5.0;
        Json j;
        if (Json::try_parse(r.body, j)) wait = j["retry_after"].as_num(5.0);
        backoff_until_ = mono() + wait + 1;
        char buf[160];
        std::snprintf(buf, sizeof buf, "Discord rate limit - pausing %.0fs. Increase the min. interval.", wait);
        set_log(buf);
        return false;
    }
    if (r.status == 401) throw AuthError();
    if (r.status == 403) throw std::runtime_error(refused_text(r.body));
    set_log("Discord returned HTTP " + std::to_string(r.status));
    return false;
}

bool Engine::push(const std::optional<std::string>& text) {
    if (!text) return discord_patch(Json());
    Json status = Json::object();
    status["text"] = u8_head(*text, STATUS_LIMIT);
    if (emoji_)
        for (auto& [k, v] : emoji_->items()) status[k] = v;
    return discord_patch(status);
}

void Engine::show_info(const TrackKey& key) {
    std::optional<std::pair<std::string, std::string>> info;
    {
        std::lock_guard lk(info_m_);
        auto it = info_.find(key.str());
        if (it != info_.end()) info = it->second;
    }
    std::optional<CacheEntry> value;
    {
        std::lock_guard lk(cache_m_);
        auto it = cache_.find(key.str());
        if (it != cache_.end()) value = it->second;
    }
    std::lock_guard lk(state_.m);
    if (!cur_key_ || !(*cur_key_ == key)) return;
    if (info) {
        state_.log = info->first;
        state_.source = info->second;
    } else {
        state_.log = "Loading lyrics\xE2\x80\xA6";
        state_.source = "";
    }
    bool has = value && !value->loading && value->value;
    put_lyrics(state_, key, has ? value->value : nullptr, info ? info->second : "",
               has ? "" : (info ? info->first : "Loading lyrics\xE2\x80\xA6"));
}

void Engine::fetch(TrackKey key, Snap snap) {
    try {
        std::weak_ptr<Engine> weak = shared_from_this();
        auto f = finder_.find(key, snap, [weak](const TrackKey& k, const Lines& l, const std::string& s) {
            if (auto self = weak.lock()) self->upgraded(k, l, s);
        });
        if (f.lines && !f.lines->empty()) {
            finish(key, *f.lines, f.src);
            return;
        }
        std::lock_guard lk(info_m_);
        if (f.trouble) {
            retry_at_[key.str()] = mono() + 30;
            info_[key.str()] = {"Couldn't reach lyrics servers \xC2\xB7 retrying soon", ""};
        } else {
            info_[key.str()] = {"No synced lyrics for this track", ""};
            stats_.add({{"lyrics_missing", 1}});
        }
    } catch (const std::exception& e) {
        std::lock_guard lk(info_m_);
        retry_at_[key.str()] = mono() + 30;
        info_[key.str()] = {std::string("Lyrics error: ") + u8_head(e.what(), 90), ""};
    }
    {
        std::lock_guard lk(cache_m_);
        cache_[key.str()] = CacheEntry{false, nullptr};
    }
    show_info(key);
}

void Engine::upgraded(const TrackKey& key, const Lines& lines, const std::string& src) {
    bool known;
    {
        std::lock_guard lk(cache_m_);
        known = cache_.count(key.str()) > 0;
    }
    if (known && !stop_evt_.is_set()) finish(key, lines, src, false);
}

void Engine::finish(const TrackKey& key, const Lines& lines, const std::string& src, bool count) {
    LyricsPtr value = prepare_lyrics(lines, cfg_.flag("hide_brackets"), cfg_.flag("hide_quotes"));
    {
        std::lock_guard lk(info_m_);
        if (value) {
            info_[key.str()] = {"Lyrics from " + src + " \xC2\xB7 " + std::to_string(value->ne.size()) + " lines", src};
        } else {
            info_[key.str()] = {"No synced lyrics for this track", ""};
        }
    }
    if (value && count) {
        stats_.add({{"lyrics_found", 1}});
        stats_.bump("sources", src);
    }
    {
        std::lock_guard lk(cache_m_);
        cache_[key.str()] = CacheEntry{false, value};
    }
    show_info(key);
}

std::optional<Engine::CacheEntry> Engine::lyrics_for(const TrackKey& key, const Snap& snap) {
    std::lock_guard lk(cache_m_);
    std::string k = key.str();
    auto it = cache_.find(k);
    bool missing = it == cache_.end();
    if (!missing && !it->second.loading && !it->second.value) {
        std::lock_guard lk2(info_m_);
        auto r = retry_at_.find(k);
        if (r != retry_at_.end() && mono() >= r->second) {
            retry_at_.erase(r);
            missing = true;
        }
    }
    if (missing) {
        if (cache_.size() > 200) cache_.clear();
        cache_[k] = CacheEntry{true, nullptr};
        std::thread([self = shared_from_this(), key, snap] {
            name_thread("lyrics lookup");
            try {
                self->fetch(key, snap);
            } catch (...) {
            }
        }).detach();
        return std::nullopt;
    }
    if (it->second.loading) return std::nullopt;
    return it->second;
}

void Engine::run() {
    {
        std::lock_guard lk(state_.m);
        state_.status = "starting";
        state_.log = "Connecting to Discord\xE2\x80\xA6";
        state_.cur = state_.nxt = state_.sent = "";
    }
    Json original;
    try {
        original = discord_get();
    } catch (const AuthError&) {
        std::lock_guard lk(state_.m);
        state_.status = "error";
        state_.log = "Discord rejected the token (401). Log in again in Accounts.";
        return;
    } catch (const std::exception& e) {
        std::lock_guard lk(state_.m);
        state_.status = "error";
        state_.log = (contains(e.what(), "Discord") ? "" : "Discord: ") + u8_head(e.what(), 110);
        return;
    }
    {
        std::lock_guard lk(state_.m);
        state_.status = "running";
        state_.log = "Sharing lyrics to Discord";
    }
    Smtc smtc;
    stats_.add({{"sessions", 1}});
    session_start_ = mono();
    try {
        main_loop(smtc);
    } catch (const AuthError&) {
        std::lock_guard lk(state_.m);
        state_.status = "error";
        state_.log = "Discord rejected the token while running. Log in again in Accounts.";
    } catch (const std::exception& e) {
        std::lock_guard lk(state_.m);
        state_.status = "error";
        state_.log = (contains(e.what(), "Discord") ? "" : "Error: ") + u8_head(e.what(), 110);
    }
    try {
        backoff_until_ = 0.0;
        discord_patch(original);
    } catch (...) {
    }
    stats_.max("longest_session", mono() - session_start_);
    stats_.save();
    store_.save();
    std::lock_guard lk(state_.m);
    state_.cur = state_.nxt = state_.sent = "";
    if (state_.status == "running") {
        state_.status = "idle";
        state_.log = "Stopped \xC2\xB7 previous status restored";
    }
}

void Engine::count(const std::optional<std::string>& sent, const std::string& cur,
                   const std::vector<std::string>& prev) {
    if (!sent || sent->empty()) return;
    stats_.add({{"updates", 1}, {"chars", static_cast<double>(u8len(*sent))}});
    if (*sent != cur || cur == NOTE) return;
    std::vector<std::string> fresh;
    for (auto& x : split(cur, SEP))
        if (!x.empty() && std::find(prev.begin(), prev.end(), x) == prev.end()) fresh.push_back(x);
    if (!fresh.empty()) {
        double words = 0;
        for (auto& x : fresh) words += static_cast<double>(split_ws(x).size());
        stats_.add({{"lines_shown", static_cast<double>(fresh.size())}, {"words", words}});
        stats_.set("last_line", u8_head(fresh.back(), 200));
    }
}

void Engine::fetch_art(Smtc& smtc, const std::optional<Snap>& snap) {
    std::string data = snap ? smtc.read_thumb(*snap) : std::string();
    if (!data.empty() || !snap) put_art(state_, data.empty() ? nullptr : std::make_shared<const std::string>(data));
}

void Engine::main_loop(Smtc& smtc) {
    const int n = static_cast<int>(std::max<int64_t>(1, cfg_.integer("lines")));
    const std::string mode = cfg_.str("mode");
    const double interval = std::max(1.0, cfg_.num("interval"));
    const double shift = cfg_.num("shift_ms");

    std::optional<std::string> last_text;
    double last_sent = 0.0;
    std::optional<TrackKey> last_key;
    std::optional<double> paused_since;
    std::string last_err;
    std::optional<Snap> snap;
    double snap_t = 0.0, next_poll = 0.0, art_retry = 0.0;
    std::pair<std::string, std::string> shown;
    std::vector<std::string> last_items;
    double tick = mono();
    double next_save = tick + 30;

    while (!stop_evt_.is_set()) {
        double t_now = mono();
        double dt = std::min(1.0, t_now - tick);
        tick = t_now;
        stats_.add({{"share_seconds", dt}, {"music_seconds", (snap && snap->playing && !snap->title.empty()) ? dt : 0.0}});
        if (t_now >= next_save) {
            next_save = t_now + 30;
            stats_.max("longest_session", t_now - session_start_);
            stats_.save();
            store_.save();
        }

        bool polled = false;
        if (mono() >= next_poll) {
            try {
                snap = smtc.snapshot();
                last_err.clear();
            } catch (const std::exception& e) {
                snap.reset();
                if (e.what() != last_err) {
                    last_err = e.what();
                    set_log("Spotify: " + u8_head(last_err, 110));
                }
            }
            snap_t = mono();
            next_poll = snap_t + 0.5;
            polled = true;
        }

        double now = mono();
        std::optional<std::string> desired = last_text;
        std::string cur, nxt;
        double next_change = 0.0;

        if (!snap || snap->title.empty() || snap->artist.empty()) {
            if (polled) {
                {
                    std::lock_guard lk(state_.m);
                    state_.title = state_.artist = "";
                    state_.dur = state_.pos = 0.0;
                    state_.playing = false;
                }
                if (last_key) put_art(state_, nullptr);
            }
            desired.reset();
            last_key.reset();
            std::lock_guard lk(state_.m);
            cur_key_.reset();
            put_lyrics(state_, std::nullopt, nullptr);
        } else {
            if (polled) {
                std::lock_guard lk(state_.m);
                state_.title = snap->title;
                state_.artist = snap->artist;
                state_.dur = snap->dur;
                state_.pos = snap->pos;
                state_.t0 = snap_t;
                state_.playing = snap->playing;
            }
            TrackKey key{snap->artist, snap->title};
            if (!last_key || !(*last_key == key)) {
                last_key = key;
                paused_since.reset();
                {
                    std::lock_guard lk(state_.m);
                    cur_key_ = key;
                }
                lyrics_for(key, *snap);
                show_info(key);
                stats_.add({{"songs_played", 1}});
                stats_.bump("tracks", snap->artist + " \xE2\x80\x93 " + snap->title);
                stats_.bump("artists", first_artist(snap->artist));
                fetch_art(smtc, snap);
                art_retry = now + 1.5;
            } else if (art_retry > 0 && polled && now >= art_retry) {
                art_retry = 0.0;
                fetch_art(smtc, snap);
            }
            std::optional<std::string> fallback;
            if (cfg_.flag("fallback")) fallback = snap->artist + " \xC2\xB7 " + snap->title;

            if (!snap->playing) {
                if (!paused_since) paused_since = now;
                if (cfg_.flag("clear_on_pause") && now - *paused_since > 3) desired.reset();
            } else {
                paused_since.reset();
                auto lyr = lyrics_for(key, *snap);
                if (!lyr || !lyr->value) {
                    desired = fallback;
                } else {
                    double pos = snap->pos + (now - snap_t);
                    if (snap->dur > 0) pos = std::min(pos, snap->dur);
                    double live = live_.shift_ms.load();
                    double sh = std::isnan(live) ? shift : live;
                    double t_ms = pos * 1000 + sh + rtt_ * 1000;
                    Composed c = compose(*lyr->value, t_ms, n, mode);
                    const auto& starts = lyr->value->starts;
                    auto up = std::upper_bound(starts.begin(), starts.end(), t_ms);
                    if (up != starts.end()) next_change = now + (*up - t_ms) / 1000.0;
                    desired = c.text ? c.text : fallback;
                    cur = c.text.value_or("");
                    nxt = c.next;
                }
            }
        }

        if (std::make_pair(cur, nxt) != shown) {
            shown = {cur, nxt};
            std::lock_guard lk(state_.m);
            state_.cur = cur;
            state_.nxt = nxt;
        }

        if (desired != last_text && now - last_sent >= interval) {
            last_sent = now;
            if (push(desired)) {
                last_text = desired;
                {
                    std::lock_guard lk(state_.m);
                    state_.sent = desired.value_or("");
                }
                count(desired, cur, last_items);
                last_items = (desired && *desired == cur && cur != NOTE) ? split(cur, SEP) : std::vector<std::string>{};
            }
        }
        double wake = next_poll;
        if (next_change > 0) wake = std::min(wake, next_change);
        if (desired != last_text) wake = std::min(wake, last_sent + interval);
        stop_evt_.wait(std::clamp(wake - mono(), 0.02, 0.5));
    }
}

}
