#include "lyrics/spotify_client.h"

#include <windows.h>
#include <bcrypt.h>

#include <chrono>
#include <cstdio>

#include "core/json.h"
#include "core/text.h"
#include "net/http.h"

namespace ly {

namespace {

const char* SERVER_TIME_URL = "https://open.spotify.com/api/server-time";
const char* TOKEN_URL = "https://open.spotify.com/api/token";
const char* LYRICS_BASE = "https://spclient.wg.spotify.com/color-lyrics/v2/track/";
const char* PRODUCT_STATE_URL = "https://spclient.wg.spotify.com/melody/v1/product_state";
const char* PATHFINDER_URL = "https://api-partner.spotify.com/pathfinder/v1/query";
const char* SEARCH_HASH = "eff59fa0a3d026b88b56fddbcf4bdfa16a186b8175a5c1a358c072e053c2e5b0";
const char* RENEW_HINT = "Log into open.spotify.com in a browser and re-export a fresh 'sp_dc' cookie.";
const char* ROTATE_HINT =
    "Spotify rotated its token secret; Yoizentra needs an update (the web player's TOTP secret changed).";
constexpr int64_t EXPIRY_SKEW_MS = 60000;

struct Secret {
    int version;
    const char* secret;
};
const Secret TOTP_SECRETS[] = {
    {61, ",7/*F(\"rLJ2oxaKL^f+E1xvP@N"},
    {60, "OmE{ZA.J^\":0FG\\\\Uz?[@WW"},
    {59, "{iOFn;4}<1PFYKPV?5{%u14]M>/V0hDH"},
};

std::string hmac_sha1(const std::string& key, const unsigned char* data, size_t len) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    unsigned char out[20] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) == 0) {
        if (BCryptCreateHash(alg, &h, nullptr, 0, (PUCHAR)key.data(), static_cast<ULONG>(key.size()), 0) == 0) {
            BCryptHashData(h, (PUCHAR)data, static_cast<ULONG>(len), 0);
            BCryptFinishHash(h, out, sizeof out, 0);
            BCryptDestroyHash(h);
        }
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return std::string(reinterpret_cast<char*>(out), sizeof out);
}

int64_t now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

net::Headers cookie_headers(const std::string& cookie) { return {{"Cookie", "sp_dc=" + cookie}}; }

net::Headers bearer(const std::string& token) {
    return {{"Authorization", "Bearer " + token}, {"app-platform", "WebPlayer"}};
}

[[noreturn]] void http_fail(int status, const std::string& url) {
    throw std::runtime_error("HTTP " + std::to_string(status) + " from " + url);
}

}

std::string spotify_totp(const std::string& secret, int64_t unix_seconds) {
    std::string key;
    for (size_t i = 0; i < secret.size(); ++i)
        key += std::to_string(static_cast<unsigned char>(secret[i]) ^ static_cast<unsigned>(i % 33 + 9));
    uint64_t counter = static_cast<uint64_t>(unix_seconds / 30);
    unsigned char msg[8];
    for (int i = 7; i >= 0; --i) {
        msg[i] = static_cast<unsigned char>(counter & 0xFF);
        counter >>= 8;
    }
    std::string d = hmac_sha1(key, msg, sizeof msg);
    int off = static_cast<unsigned char>(d[19]) & 0x0F;
    uint32_t code = ((static_cast<unsigned char>(d[off]) & 0x7F) << 24) | (static_cast<unsigned char>(d[off + 1]) << 16) |
                    (static_cast<unsigned char>(d[off + 2]) << 8) | static_cast<unsigned char>(d[off + 3]);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%06u", code % 1000000u);
    return buf;
}

std::string SpotifyClient::exchange(int64_t& expires_ms) {
    bool seen_expired = false;
    try {
        auto st = net::get(SERVER_TIME_URL, cookie_headers(cookie_), 10000);
        if (st.status == 404) throw std::runtime_error("not found");
        Json sj = st.json();
        const Json& stv = sj["serverTime"];
        if (!stv.is_number()) throw std::runtime_error("bad server time");
        int64_t server_s = stv.as_int();
        int64_t now_s = now_ms() / 1000;
        for (auto& s : TOTP_SECRETS) {
            std::string url = std::string(TOKEN_URL) + "?reason=init&productType=web-player&totp=" +
                              spotify_totp(s.secret, now_s) + "&totpServer=" + spotify_totp(s.secret, server_s) +
                              "&totpVer=" + std::to_string(s.version);
            auto r = net::get(url, cookie_headers(cookie_), 10000);
            if (r.status == 404) throw std::runtime_error("not found");
            Json b = r.json();
            if (!b.is_object()) throw SpAuthError(std::string("Spotify rejected the 'sp_dc' cookie. ") + RENEW_HINT);
            if (b["error"].as_str() == "totpVerExpired" || (b["totpVerExpired"].is_bool() && b["totpVerExpired"].as_bool())) {
                seen_expired = true;
                continue;
            }
            if (b["isAnonymous"].is_null() ? true : b["isAnonymous"].truthy())
                throw SpAuthError(std::string("Spotify rejected the 'sp_dc' cookie. ") + RENEW_HINT);
            const Json& tok = b["accessToken"];
            const Json& exp = b["accessTokenExpirationTimestampMs"];
            if (!tok.is_string() || tok.as_str().empty() || !exp.is_int())
                throw SpAuthError(std::string("Spotify rejected the 'sp_dc' cookie. ") + RENEW_HINT);
            expires_ms = exp.as_int();
            return tok.as_str();
        }
    } catch (const SpAuthError&) {
        throw;
    } catch (const std::exception&) {
        throw SpAuthError(std::string("Cookie token exchange failed. ") + RENEW_HINT);
    }
    if (seen_expired) throw SpAuthError(ROTATE_HINT);
    throw SpAuthError(std::string("Spotify rejected the 'sp_dc' cookie. ") + RENEW_HINT);
}

std::string SpotifyClient::token() {
    std::lock_guard lk(m_);
    if (!token_.empty() && now_ms() < expires_ms_ - EXPIRY_SKEW_MS) return token_;
    int64_t exp = 0;
    token_ = exchange(exp);
    expires_ms_ = exp;
    return token_;
}

void SpotifyClient::invalidate() {
    std::lock_guard lk(m_);
    token_.clear();
    expires_ms_ = 0;
}

bool SpotifyClient::is_premium() {
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto r = net::get(PRODUCT_STATE_URL, bearer(token()), 10000);
        if (r.status == 401) {
            if (attempt == 0) {
                invalidate();
                continue;
            }
            throw SpAuthError("Spotify rejected the cookie token for product-state (HTTP 401).");
        }
        if (r.status == 404) throw SpNotFound("product state not found");
        if (r.status >= 400) http_fail(r.status, PRODUCT_STATE_URL);
        Json b;
        if (!Json::try_parse(r.body, b)) throw std::runtime_error("Product-state response was not JSON.");
        return b.get_str("product") == "premium";
    }
    return false;
}

std::vector<SpTrack> SpotifyClient::search(const std::string& q, int limit) {
    Json vars = Json::object();
    vars["searchTerm"] = q;
    vars["offset"] = 0;
    vars["limit"] = limit;
    vars["numberOfTopResults"] = 5;
    vars["includeAudiobooks"] = true;
    vars["includePreReleases"] = true;
    vars["includeAlbumPreReleases"] = false;
    vars["includeAuthors"] = false;
    vars["includeEpisodeContentRatingsV2"] = false;
    Json ext = Json::object();
    ext["persistedQuery"]["version"] = 1;
    ext["persistedQuery"]["sha256Hash"] = SEARCH_HASH;
    std::string url = std::string(PATHFINDER_URL) + "?" +
                      net::query({{"operationName", "searchDesktop"}, {"variables", vars.dump()}, {"extensions", ext.dump()}});
    Json body;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto r = net::get(url, bearer(token()), 10000);
        if (r.status == 401 && attempt == 0) {
            invalidate();
            continue;
        }
        if (r.status == 404) throw SpNotFound("search not found");
        if (r.status >= 400) http_fail(r.status, "Spotify search");
        if (!Json::try_parse(r.body, body)) throw std::runtime_error("Search response was not JSON.");
        break;
    }
    for (auto& e : body["errors"].arr())
        if (e.get_str("message") == "PersistedQueryNotFound")
            throw std::runtime_error("Spotify changed their persisted-query API (PersistedQueryNotFound).");
    std::vector<SpTrack> out;
    for (auto& item : body["data"]["searchV2"]["tracksV2"]["items"].arr()) {
        const Json& d = item["item"]["data"];
        std::string uri = d.get_str("uri"), name = d.get_str("name");
        if (uri.empty() || name.empty()) continue;
        SpTrack t;
        t.id = d.get_str("id");
        if (t.id.empty()) t.id = uri.substr(uri.rfind(':') + 1);
        t.name = name;
        t.duration_ms = d["duration"]["totalMilliseconds"].as_int(0);
        for (auto& a : d["artists"]["items"].arr()) t.artists.push_back(a["profile"].get_str("name"));
        out.push_back(std::move(t));
    }
    return out;
}

SpLyrics SpotifyClient::get_lyrics(const std::string& track_id) {
    std::string url = std::string(LYRICS_BASE) + track_id + "?format=json&vocalRemoval=false&market=from_token";
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto r = net::get(url, bearer(token()), 10000);
        if (r.status == 404) throw SpNotFound("No lyrics for track " + track_id + ".");
        if (r.status == 401) {
            if (attempt == 0) {
                invalidate();
                continue;
            }
            throw SpAuthError("Spotify rejected the cookie token for lyrics (HTTP 401).");
        }
        if (r.status == 403) http_fail(403, "Spotify lyrics");
        if (r.status == 429) throw std::runtime_error("Rate limited by Spotify");
        if (r.status >= 400) http_fail(r.status, "Spotify lyrics");
        Json b;
        if (!Json::try_parse(r.body, b)) throw std::runtime_error("Lyrics response was not JSON.");
        const Json& ly = b["lyrics"];
        if (!ly.is_object() || !ly["lines"].is_array()) throw std::runtime_error("Lyrics payload missing 'lyrics.lines'.");
        SpLyrics out;
        out.sync_type = ly.get_str("syncType", "UNSYNCED");
        for (auto& l : ly["lines"].arr()) {
            std::string words = l.get_str("words");
            if (words.empty()) continue;
            const Json& st = l["startTimeMs"];
            int ms = st.is_string() ? static_cast<int>(st.as_int(0)) : static_cast<int>(st.is_int() ? st.as_int() : 0);
            out.lines.push_back({ms, words});
        }
        return out;
    }
    throw SpAuthError("Spotify rejected the cookie token for lyrics (HTTP 401).");
}

}
