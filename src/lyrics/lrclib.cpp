#include "lyrics/lrclib.h"

#include <cmath>
#include <utility>

#include "core/app_info.h"
#include "core/text.h"
#include "net/http.h"

namespace ly {

std::optional<Lines> lrclib_lyrics(const std::string& title, const std::string& artist, const std::string& album,
                                   double dur) {
    net::Headers headers = {{"User-Agent", std::string("Yoizentra/") + APP_VERSION + " (private use)"}};
    std::string fa = first_artist(artist);
    std::vector<std::pair<std::string, std::string>> params = {{"track_name", title}, {"artist_name", fa}};
    if (!album.empty()) params.emplace_back("album_name", album);
    if (dur > 0) params.emplace_back("duration", std::to_string(static_cast<long long>(std::llround(dur))));
    auto r = net::get(std::string(LRCLIB_URL) + "/get?" + net::query(params), headers, 8000);
    if (r.status == 200) {
        Json j;
        if (Json::try_parse(r.body, j)) {
            std::string synced = j.get_str("syncedLyrics");
            if (!synced.empty()) return parse_lrc(synced);
        }
    }

    std::string nt = norm(title), na = norm(fa);
    std::optional<std::string> best;
    int best_score = 0;
    double best_diff = 0;
    const std::vector<std::vector<std::pair<std::string, std::string>>> queries = {
        {{"track_name", title}, {"artist_name", fa}},
        {{"q", title + " " + fa}},
    };
    for (auto& q : queries) {
        auto rs = net::get(std::string(LRCLIB_URL) + "/search?" + net::query(q), headers, 8000);
        if (rs.status != 200) continue;
        Json list;
        if (!Json::try_parse(rs.body, list)) continue;
        for (auto& item : list.arr()) {
            std::string synced = item.get_str("syncedLyrics");
            if (synced.empty()) continue;
            std::string it = norm(item.get_str("trackName")), ia = norm(item.get_str("artistName"));
            int score;
            if (it == nt) score = 3;
            else if (!nt.empty() && !it.empty() && (contains(it, nt) || contains(nt, it))) score = 1;
            else continue;
            if (!na.empty() && (contains(ia, na) || contains(na, ia))) score += 2;
            else if (!na.empty()) continue;
            double idur = item["duration"].as_num(0);
            double diff = (dur > 0 && idur > 0) ? std::fabs(idur - dur) : 0.0;
            if (dur > 0 && diff > 25) continue;
            if (!best || score > best_score || (score == best_score && diff < best_diff)) {
                best = synced;
                best_score = score;
                best_diff = diff;
            }
        }
        if (best && best_diff <= 3) break;
    }
    if (!best) return std::nullopt;
    return parse_lrc(*best);
}

}
