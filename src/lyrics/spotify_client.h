#pragma once
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include "lyrics/lrc.h"

namespace ly {

class SpAuthError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
class SpNotFound : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct SpTrack {
    std::string id, name;
    std::vector<std::string> artists;
    int64_t duration_ms = 0;
};

struct SpLyrics {
    std::string sync_type;
    Lines lines;
};

class SpotifyClient {
public:
    explicit SpotifyClient(std::string sp_dc) : cookie_(std::move(sp_dc)) {}
    bool is_premium();
    std::vector<SpTrack> search(const std::string& query, int limit);
    SpLyrics get_lyrics(const std::string& track_id);

private:
    std::string token();
    void invalidate();
    std::string exchange(int64_t& expires_ms);
    std::string cookie_;
    std::mutex m_;
    std::string token_;
    int64_t expires_ms_ = 0;
};

std::string spotify_totp(const std::string& secret, int64_t unix_seconds);

}
