#include "wrapped/roblox_scan.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <thread>

#include "core/app_info.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"
#include "wrapped/util.h"

namespace ly::roblox {

using wrapped::Counter;
using wrapped::ScanMsg;

fs::path result_path() { return data_dir() / "roblox_wrapped.json"; }

fs::path img_dir() {
    auto p = data_dir() / "roblox_img";
    std::error_code ec;
    fs::create_directories(p, ec);
    return p;
}

Json load_result() {
    std::string text;
    Json d;
    if (!read_file(result_path(), text) || !Json::try_parse(text, d) || !d.is_object() || !d.contains("user"))
        return Json();
    return d;
}

namespace {

struct Interrupted {};
struct AuthError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

std::string ids_csv(const std::vector<int64_t>& ids, size_t from, size_t n) {
    std::string s;
    for (size_t i = from; i < ids.size() && i < from + n; ++i) {
        if (!s.empty()) s += ",";
        s += std::to_string(ids[i]);
    }
    return s;
}

double when_of(const Json& j) {
    double t = parse_iso(j.str());
    return std::isnan(t) ? 0 : t;
}

std::string clean_cookie(std::string c) {
    c = trim(c);
    const std::string pre = ".ROBLOSECURITY=";
    if (c.rfind(pre, 0) == 0) c = c.substr(pre.size());
    if (auto semi = c.find(';'); semi != std::string::npos) c = c.substr(0, semi);
    return trim(c);
}

Json kv(const std::string& k, double v) {
    Json a = Json::array();
    a.push_back(k);
    a.push_back(v);
    return a;
}

}

RobloxScan::RobloxScan(std::string cookie, int days, std::function<void(ScanMsg)> sink)
    : cookie_(clean_cookie(std::move(cookie))), days_(days), sink_(std::move(sink)) {}

void RobloxScan::start() {
    alive_ = true;
    auto self = shared_from_this();
    std::thread([self] {
        name_thread("roblox scan");
        self->run();
        self->alive_ = false;
    }).detach();
}

void RobloxScan::progress(const std::string& label) {
    ++step_;
    ScanMsg m;
    m.done = step_;
    m.total = std::max(30, step_ + 1);
    m.label = label;
    sink_(m);
}

Json RobloxScan::request(const std::string& method, const std::string& url, const std::string& body) {
    for (int tries = 0; tries < 12; ++tries) {
        if (stop_evt_.is_set()) throw Interrupted{};
        net::Request rq;
        rq.method = method;
        rq.url = url;
        rq.body = body;
        rq.timeout_ms = 20000;
        rq.headers = {{"Cookie", ".ROBLOSECURITY=" + cookie_}, {"User-Agent", BROWSER_UA}, {"Accept", "application/json"}};
        if (method != "GET") {
            rq.headers.emplace_back("Content-Type", "application/json");
            if (!csrf_.empty()) rq.headers.emplace_back("X-CSRF-TOKEN", csrf_);
        }
        net::Response r;
        try {
            r = net::send(rq);
        } catch (const net::NetError&) {
            if (stop_evt_.wait(std::min(10.0, 1.5 * (tries + 1)))) throw Interrupted{};
            continue;
        }
        if (r.status == 403 && method != "GET") {
            std::string t = r.header("x-csrf-token");
            if (!t.empty() && t != csrf_) {
                csrf_ = t;
                continue;
            }
        }
        if (r.status == 429) {
            if (stop_evt_.wait(3.0 + tries)) throw Interrupted{};
            continue;
        }
        if (r.status >= 500) {
            if (stop_evt_.wait(std::min(10.0, 2.0 * (tries + 1)))) throw Interrupted{};
            continue;
        }
        if (r.status == 401 && url.find("/users/authenticated") != std::string::npos)
            throw AuthError("Roblox rejected the cookie. Log in again.");
        if (r.status < 200 || r.status >= 300) return Json();
        Json out;
        if (!Json::try_parse(r.body, out)) return Json();
        return out;
    }
    return Json();
}

Json RobloxScan::get(const std::string& url) { return request("GET", url, ""); }
Json RobloxScan::post(const std::string& url, const Json& body) { return request("POST", url, body.dump()); }

void RobloxScan::pages(const std::string& url, int max_pages, const std::function<bool(const Json&)>& each) {
    std::string cursor;
    for (int p = 0; p < max_pages; ++p) {
        std::string u = url + (url.find('?') == std::string::npos ? "?" : "&") + "cursor=" + net::url_encode(cursor);
        Json page = get(u);
        if (!page.is_object()) return;
        if (each(page)) return;
        cursor = page["nextPageCursor"].str();
        if (cursor.empty()) return;
    }
}

void RobloxScan::run() {
    ScanMsg out;
    Json res;
    try {
        res = scan();
    } catch (const Interrupted&) {
        out.kind = ScanMsg::Stopped;
        sink_(out);
        return;
    } catch (const std::exception& e) {
        out.kind = ScanMsg::Error;
        out.error = u8_head(e.what()[0] ? e.what() : "error", 160);
        sink_(out);
        return;
    }
    write_atomic(result_path(), res.dump());
    out.kind = ScanMsg::Done;
    out.result = std::make_shared<const Json>(std::move(res));
    sink_(out);
}

Json RobloxScan::scan() {
    if (cookie_.empty()) throw AuthError("Log in with Roblox first.");
    double now = unix_now(), since = days_ > 0 ? now - days_ * 86400.0 : 0;
    progress("Reading your account\xE2\x80\xA6");
    Json me = get("https://users.roblox.com/v1/users/authenticated");
    int64_t uid = me["id"].as_int();
    if (!uid) throw AuthError("Roblox didn't return your account. Log in again.");
    std::string U = std::to_string(uid);

    Json res = Json::object();
    res["v"] = 1;
    res["when"] = now;
    res["since"] = since;
    res["days"] = static_cast<int64_t>(days_);

    Json info = get("https://users.roblox.com/v1/users/" + U);
    Json user = Json::object();
    user["id"] = uid;
    user["name"] = me["name"].str();
    user["display"] = me["displayName"].str().empty() ? me["name"].str() : me["displayName"].str();
    user["created"] = when_of(info["created"]);
    if (days_ <= 0) {
        since = when_of(info["created"]);
        res["since"] = since;
    }
    user["about"] = u8_head(info["description"].str(), 300);
    user["verified"] = info["hasVerifiedBadge"].truthy();
    progress("Robux and Premium\xE2\x80\xA6");
    Json cur = get("https://economy.roblox.com/v1/users/" + U + "/currency");
    user["robux"] = cur.is_object() && cur.contains("robux") ? Json(cur["robux"].as_int()) : Json();
    Json prem = get("https://premiumfeatures.roblox.com/v1/users/" + U + "/validate-membership");
    user["premium"] = prem.truthy();
    res["user"] = user;

    Json names = Json::array();
    pages("https://users.roblox.com/v1/users/" + U + "/username-history?limit=100&sortOrder=Asc", 5, [&](const Json& p) {
        for (auto& x : p["data"].arr())
            if (!x["name"].str().empty()) names.push_back(x["name"].str());
        return false;
    });
    res["past_names"] = names;

    progress("Your friends\xE2\x80\xA6");
    Json counts = Json::object();
    counts["friends"] = get("https://friends.roblox.com/v1/users/" + U + "/friends/count")["count"].as_int();
    counts["followers"] = get("https://friends.roblox.com/v1/users/" + U + "/followers/count")["count"].as_int();
    counts["following"] = get("https://friends.roblox.com/v1/users/" + U + "/followings/count")["count"].as_int();
    counts["requests"] = get("https://friends.roblox.com/v1/user/friend-requests/count")["count"].as_int();
    res["counts"] = counts;

    std::vector<int64_t> fids;
    std::map<int64_t, Json> fr;
    Json r1_ = get("https://friends.roblox.com/v1/users/" + U + "/friends");
    for (auto& x : r1_["data"].arr()) {
        int64_t id = x["id"].as_int();
        if (!id || fr.count(id)) continue;
        fids.push_back(id);
        Json f = Json::object();
        f["id"] = id;
        f["name"] = x["name"].str();
        f["display"] = x["displayName"].str();
        fr[id] = f;
    }
    if (fids.empty() && counts["friends"].as_int() > 0) {
        pages("https://friends.roblox.com/v1/users/" + U + "/friends/find?limit=50", 40, [&](const Json& p) {
            for (auto& x : p["PageItems"].is_array() ? p["PageItems"].arr() : p["data"].arr()) {
                int64_t id = x["id"].as_int();
                if (!id || fr.count(id)) continue;
                fids.push_back(id);
                Json f = Json::object();
                f["id"] = id;
                fr[id] = f;
            }
            if (p.contains("NextCursor")) return p["NextCursor"].str().empty();
            return false;
        });
    }
    progress("Your friends\xE2\x80\xA6");
    for (size_t i = 0; i < fids.size(); i += 100) {
        Json ids = Json::array();
        for (size_t k = i; k < fids.size() && k < i + 100; ++k) ids.push_back(fids[k]);
        Json body = Json::object();
        body["userIds"] = ids;
        body["excludeBannedUsers"] = false;
        Json r2_ = post("https://users.roblox.com/v1/users", body);
        for (auto& x : r2_["data"].arr()) {
            auto it = fr.find(x["id"].as_int());
            if (it == fr.end()) continue;
            it->second["name"] = x["name"].str();
            it->second["display"] = x["displayName"].str();
            it->second["verified"] = x["hasVerifiedBadge"].truthy();
        }
    }
    progress("Who's online\xE2\x80\xA6");
    int online = 0, in_game = 0, studio = 0;
    Counter playing;
    std::map<std::string, std::string> playing_name;
    for (size_t i = 0; i < fids.size(); i += 50) {
        Json ids = Json::array();
        for (size_t k = i; k < fids.size() && k < i + 50; ++k) ids.push_back(fids[k]);
        Json body = Json::object();
        body["userIds"] = ids;
        Json r3_ = post("https://presence.roblox.com/v1/presence/users", body);
        for (auto& p : r3_["userPresences"].arr()) {
            auto it = fr.find(p["userId"].as_int());
            if (it == fr.end()) continue;
            int64_t t = p["userPresenceType"].as_int();
            it->second["presence"] = t;
            it->second["last_online"] = when_of(p["lastOnline"]);
            if (t >= 1) ++online;
            if (t == 2) ++in_game;
            if (t == 3) ++studio;
            std::string game = p["lastLocation"].str();
            int64_t uni = p["universeId"].as_int();
            if (t == 2 && !game.empty()) {
                it->second["game"] = game;
                std::string key = uni ? std::to_string(uni) : "n:" + game;
                playing.add(key);
                playing_name[key] = game;
                if (uni) it->second["universe"] = uni;
            }
        }
    }
    Json friends = Json::array();
    for (int64_t id : fids) friends.push_back(fr[id]);
    std::stable_sort(friends.arr().begin(), friends.arr().end(), [](const Json& a, const Json& b) {
        return a["presence"].as_int() > b["presence"].as_int();
    });
    res["friends"] = friends;
    Json live = Json::object();
    live["online"] = online;
    live["in_game"] = in_game;
    live["studio"] = studio;
    Json pg = Json::array();
    for (auto& [k, v] : playing.most_common(10)) {
        Json g = Json::object();
        g["key"] = k;
        g["name"] = playing_name[k];
        g["friends"] = v;
        if (k.rfind("n:", 0) != 0) g["universe"] = static_cast<int64_t>(std::stoll(k));
        pg.push_back(g);
    }
    live["games"] = pg;
    res["now"] = live;

    progress("Your badges\xE2\x80\xA6");
    struct Badge {
        int64_t id, place;
        std::string name;
        double rate, awarded = 0;
        int64_t owners;
    };
    std::vector<Badge> badges;
    int64_t badges_all = 0;
    bool older = false;
    pages("https://badges.roblox.com/v1/users/" + U + "/badges?limit=100&sortOrder=Desc", days_ > 0 ? 80 : 400, [&](const Json& p) {
        std::vector<Badge> got;
        for (auto& b : p["data"].arr()) {
            Badge x{b["id"].as_int(), b["awarder"]["id"].as_int(), b["displayName"].str().empty() ? b["name"].str() : b["displayName"].str(),
                    b["statistics"]["winRatePercentage"].as_num(), 0, b["statistics"]["awardedCount"].as_int()};
            if (x.id) got.push_back(x);
        }
        badges_all += static_cast<int64_t>(got.size());
        for (size_t i = 0; i < got.size(); i += 50) {
            std::string q;
            for (size_t k = i; k < got.size() && k < i + 50; ++k) q += (q.empty() ? "" : ",") + std::to_string(got[k].id);
            std::map<int64_t, double> at;
            Json r4_ = get("https://badges.roblox.com/v1/users/" + U + "/badges/awarded-dates?badgeIds=" + q);
            for (auto& d : r4_["data"].arr())
                at[d["badgeId"].as_int()] = when_of(d["awardedDate"]);
            for (size_t k = i; k < got.size() && k < i + 50; ++k) got[k].awarded = at.count(got[k].id) ? at[got[k].id] : 0;
        }
        progress("Your badges \xC2\xB7 " + wrapped::fmt_num(badges_all));
        int in_period = 0;
        for (auto& b : got)
            if (b.awarded >= since) {
                badges.push_back(b);
                ++in_period;
            }
        if (!got.empty() && !in_period) older = true;
        return older;
    });
    std::sort(badges.begin(), badges.end(), [](const Badge& a, const Badge& b) { return a.awarded < b.awarded; });

    std::map<int64_t, int64_t> place_uni;
    std::map<int64_t, std::string> uni_name;
    std::map<int64_t, int64_t> uni_visits, uni_playing;
    {
        std::set<int64_t> pl;
        for (auto& b : badges) pl.insert(b.place);
        std::vector<int64_t> v(pl.begin(), pl.end());
        progress("Looking up games\xE2\x80\xA6");
        for (size_t i = 0; i < v.size(); i += 50) {
            std::string q;
            for (size_t k = i; k < v.size() && k < i + 50; ++k) q += (q.empty() ? "?" : "&") + std::string("placeIds=") + std::to_string(v[k]);
            Json r5_ = get("https://games.roblox.com/v1/games/multiget-place-details" + q);
            for (auto& g : r5_.arr()) {
                int64_t p = g["placeId"].as_int(), u = g["universeId"].as_int();
                if (p && u) {
                    place_uni[p] = u;
                    uni_name[u] = g["name"].str();
                }
            }
        }
        for (int64_t p : v)
            if (!place_uni.count(p)) place_uni[p] = p;
    }
    Counter game_badges;
    std::map<int64_t, double> g_first, g_last;
    std::map<int64_t, std::set<std::string>> g_days;
    Counter months, weekdays, hours;
    std::set<std::string> days_set;
    for (auto& b : badges) {
        int64_t u = place_uni[b.place];
        std::string k = std::to_string(u);
        game_badges.add(k);
        if (!g_first.count(u)) g_first[u] = b.awarded;
        g_last[u] = b.awarded;
        std::string day = wrapped::day_key(b.awarded);
        g_days[u].insert(day);
        days_set.insert(day);
        months.add(local_time_str("%Y-%m", b.awarded));
        std::tm t = local_tm(b.awarded);
        weekdays.add(std::to_string(t.tm_wday));
        hours.add(std::to_string(t.tm_hour));
    }

    Json favs = Json::array(), made = Json::array();
    progress("Your favourite games\xE2\x80\xA6");
    Json r6_ = get("https://games.roblox.com/v2/users/" + U + "/favorite/games?limit=50&sortOrder=Desc");
    for (auto& g : r6_["data"].arr()) {
        Json f = Json::object();
        f["id"] = g["id"].as_int();
        f["name"] = g["name"].str();
        f["visits"] = g["placeVisits"].as_int();
        favs.push_back(f);
    }
    progress("Games you made\xE2\x80\xA6");
    int64_t made_visits = 0;
    pages("https://games.roblox.com/v2/users/" + U + "/games?accessFilter=2&limit=50&sortOrder=Asc", 4, [&](const Json& p) {
        for (auto& g : p["data"].arr()) {
            Json f = Json::object();
            f["id"] = g["id"].as_int();
            f["name"] = g["name"].str();
            f["visits"] = g["placeVisits"].as_int();
            f["created"] = when_of(g["created"]);
            made_visits += g["placeVisits"].as_int();
            made.push_back(f);
        }
        return false;
    });
    std::stable_sort(made.arr().begin(), made.arr().end(),
                     [](const Json& a, const Json& b) { return a["visits"].as_int() > b["visits"].as_int(); });

    {
        std::set<int64_t> want;
        for (auto& [k, v] : game_badges.most_common(30)) want.insert(std::stoll(k));
        for (auto& g : pg.arr())
            if (g.contains("universe")) want.insert(g["universe"].as_int());
        std::vector<int64_t> v(want.begin(), want.end());
        progress("Looking up games\xE2\x80\xA6");
        for (size_t i = 0; i < v.size(); i += 50) {
            Json r7_ = get("https://games.roblox.com/v1/games?universeIds=" + ids_csv(v, i, 50));
            for (auto& g : r7_["data"].arr()) {
                int64_t u = g["id"].as_int();
                if (!u) continue;
                if (uni_name[u].empty()) uni_name[u] = g["name"].str();
                uni_visits[u] = g["visits"].as_int();
                uni_playing[u] = g["playing"].as_int();
            }
        }
    }
    Json games = Json::array();
    for (auto& [k, v] : game_badges.most_common(30)) {
        int64_t u = std::stoll(k);
        Json g = Json::object();
        g["id"] = u;
        g["name"] = uni_name[u].empty() ? std::string("A Roblox game") : uni_name[u];
        g["badges"] = v;
        g["days"] = static_cast<int64_t>(g_days[u].size());
        g["first"] = g_first[u];
        g["last"] = g_last[u];
        g["visits"] = uni_visits[u];
        g["playing"] = uni_playing[u];
        games.push_back(g);
    }
    Json bj = Json::object();
    bj["count"] = static_cast<int64_t>(badges.size());
    bj["checked"] = badges_all;
    bj["games"] = games;
    bj["game_count"] = static_cast<int64_t>(game_badges.size());
    bj["active_days"] = static_cast<int64_t>(days_set.size());
    auto [streak, streak_end] = wrapped::longest_streak(days_set);
    bj["streak"] = streak;
    bj["streak_end"] = streak_end;
    bj["months"] = wrapped::top_list(months, 400);
    bj["weekdays"] = wrapped::top_list(weekdays, 7);
    bj["hours"] = wrapped::top_list(hours, 24);
    std::vector<const Badge*> rare;
    for (auto& b : badges)
        if (b.rate > 0) rare.push_back(&b);
    std::sort(rare.begin(), rare.end(), [](const Badge* a, const Badge* b) { return a->rate < b->rate; });
    Json rj = Json::array();
    for (size_t i = 0; i < rare.size() && i < 8; ++i) {
        Json r = Json::object();
        r["name"] = rare[i]->name;
        int64_t u = place_uni[rare[i]->place];
        r["game"] = uni_name[u];
        r["rate"] = rare[i]->rate;
        r["owners"] = rare[i]->owners;
        r["when"] = rare[i]->awarded;
        rj.push_back(r);
    }
    bj["rarest"] = rj;
    if (!badges.empty()) {
        Json f = Json::object();
        f["name"] = badges.front().name;
        f["game"] = uni_name[place_uni[badges.front().place]];
        f["when"] = badges.front().awarded;
        bj["first"] = f;
        Json l = Json::object();
        l["name"] = badges.back().name;
        l["game"] = uni_name[place_uni[badges.back().place]];
        l["when"] = badges.back().awarded;
        bj["last"] = l;
    }
    res["badges"] = bj;
    res["favorites"] = favs;
    res["made"] = made;
    res["made_visits"] = made_visits;

    progress("Your purchases\xE2\x80\xA6");
    struct Buy {
        std::string name, type, game;
        int64_t price;
        double when;
    };
    std::vector<Buy> buys;
    auto read_tx = [&](const std::string& type, const std::function<void(const Json&)>& fn) {
        int n = 0;
        pages("https://economy.roblox.com/v2/users/" + U + "/transactions?transactionType=" + type + "&limit=100", days_ > 0 ? 60 : 400,
              [&](const Json& p) {
                  bool old = false;
                  for (auto& t : p["data"].arr()) {
                      double w = when_of(t["created"]);
                      if (w && w < since) {
                          old = true;
                          continue;
                      }
                      fn(t);
                      ++n;
                  }
                  if (type == "Purchase") progress("Your purchases \xC2\xB7 " + wrapped::fmt_num(n));
                  return old;
              });
    };
    read_tx("Purchase", [&](const Json& t) {
        const Json& d = t["details"];
        std::string game = d["place"]["name"].str();
        if (game.empty() && t["agent"]["type"].str() == "Group") game = t["agent"]["name"].str();
        buys.push_back({d["name"].str(), d["type"].str(), game, std::llabs(t["currency"]["amount"].as_int()), when_of(t["created"])});
    });
    int64_t sold = 0, sold_n = 0, bought_rbx = 0, bought_rbx_n = 0;
    progress("Your sales\xE2\x80\xA6");
    read_tx("Sale", [&](const Json& t) {
        sold += std::llabs(t["currency"]["amount"].as_int());
        ++sold_n;
    });
    progress("Robux you bought\xE2\x80\xA6");
    read_tx("CurrencyPurchase", [&](const Json& t) {
        bought_rbx += std::llabs(t["currency"]["amount"].as_int());
        ++bought_rbx_n;
    });
    int64_t spent = 0;
    Counter by_game, by_type, spend_months, item_count;
    for (auto& b : buys) {
        spent += b.price;
        if (!b.game.empty()) by_game.add(b.game, static_cast<double>(b.price));
        by_type.add(b.type.empty() ? "Other" : b.type, static_cast<double>(b.price));
        spend_months.add(local_time_str("%Y-%m", b.when), static_cast<double>(b.price));
        item_count.add(b.name);
    }
    std::vector<const Buy*> top_b;
    for (auto& b : buys) top_b.push_back(&b);
    std::stable_sort(top_b.begin(), top_b.end(), [](const Buy* a, const Buy* b) { return a->price > b->price; });
    Json items = Json::array();
    for (size_t i = 0; i < top_b.size() && i < 15; ++i) {
        Json it = Json::object();
        it["name"] = top_b[i]->name;
        it["type"] = top_b[i]->type;
        it["game"] = top_b[i]->game;
        it["price"] = top_b[i]->price;
        it["when"] = top_b[i]->when;
        items.push_back(it);
    }
    Json sp = Json::object();
    sp["spent"] = spent;
    sp["count"] = static_cast<int64_t>(buys.size());
    sp["free"] = static_cast<int64_t>(std::count_if(buys.begin(), buys.end(), [](const Buy& b) { return b.price == 0; }));
    sp["items"] = items;
    sp["by_game"] = wrapped::top_list(by_game, 10);
    sp["by_type"] = wrapped::top_list(by_type, 8);
    sp["months"] = wrapped::top_list(spend_months, 400);
    sp["repeat"] = wrapped::top_list(item_count, 3);
    sp["sold"] = sold;
    sp["sold_count"] = sold_n;
    sp["robux_bought"] = bought_rbx;
    sp["robux_bought_count"] = bought_rbx_n;
    progress("Robux totals\xE2\x80\xA6");
    std::string frame = days_ <= 31 ? "Month" : "Year";
    Json tot = get("https://economy.roblox.com/v2/users/" + U + "/transaction-totals?timeFrame=" + frame + "&transactionType=summary");
    if (tot.is_object()) {
        tot["frame"] = frame;
        sp["totals"] = tot;
    }
    res["robux"] = sp;

    progress("Your groups\xE2\x80\xA6");
    Json groups = Json::array();
    Json r8_ = get("https://groups.roblox.com/v1/users/" + U + "/groups/roles");
    for (auto& g : r8_["data"].arr()) {
        Json x = Json::object();
        x["id"] = g["group"]["id"].as_int();
        x["name"] = g["group"]["name"].str();
        x["members"] = g["group"]["memberCount"].as_int();
        x["role"] = g["role"]["name"].str();
        x["rank"] = g["role"]["rank"].as_int();
        x["owner"] = g["group"]["owner"]["userId"].as_int() == uid;
        x["primary"] = g["isPrimaryGroup"].truthy();
        groups.push_back(x);
    }
    std::stable_sort(groups.arr().begin(), groups.arr().end(),
                     [](const Json& a, const Json& b) { return a["members"].as_int() > b["members"].as_int(); });
    res["groups"] = groups;

    progress("Your limiteds\xE2\x80\xA6");
    int64_t rap = 0, lim_n = 0;
    std::vector<std::pair<int64_t, std::string>> lims;
    pages("https://inventory.roblox.com/v1/users/" + U + "/assets/collectibles?limit=100&sortOrder=Desc", 20, [&](const Json& p) {
        for (auto& a : p["data"].arr()) {
            int64_t v = a["recentAveragePrice"].as_int();
            rap += v;
            ++lim_n;
            lims.emplace_back(v, a["name"].str());
        }
        return false;
    });
    std::sort(lims.begin(), lims.end(), [](auto& a, auto& b) { return a.first > b.first; });
    Json lj = Json::object();
    lj["count"] = lim_n;
    lj["rap"] = rap;
    Json lt = Json::array();
    for (size_t i = 0; i < lims.size() && i < 8; ++i) lt.push_back(kv(lims[i].second, static_cast<double>(lims[i].first)));
    lj["top"] = lt;
    res["limiteds"] = lj;

    progress("Your avatar\xE2\x80\xA6");
    res["wearing"] = static_cast<int64_t>(get("https://avatar.roblox.com/v1/users/" + U + "/currently-wearing")["assetIds"].size());
    int64_t trades = 0;
    pages("https://trades.roblox.com/v1/trades/Completed?limit=100&sortOrder=Desc", 10, [&](const Json& p) {
        bool old = false;
        for (auto& t : p["data"].arr()) {
            if (when_of(t["created"]) < since) old = true;
            else ++trades;
        }
        return old;
    });
    res["trades"] = trades;

    pictures(res);
    return res;
}

void RobloxScan::pictures(Json& res) {
    progress("Downloading pictures\xE2\x80\xA6");
    auto folder = img_dir();
    struct Job {
        std::string key, url, name;
        bool ok = false;
    };
    std::vector<Job> jobs;
    auto links = [&](const std::string& url, const std::string& prefix) {
        Json r9_ = get(url);
        for (auto& d : r9_["data"].arr()) {
            std::string u = d["imageUrl"].str();
            if (d["state"].str() == "Completed" && !u.empty()) {
                std::string id = std::to_string(d["targetId"].as_int());
                jobs.push_back({prefix + id, u, prefix.substr(0, 1) + "_" + id + ".png"});
            }
        }
    };
    std::vector<int64_t> users = {res["user"]["id"].as_int()};
    for (auto& f : res["friends"].arr())
        if (users.size() < 100 && (f["presence"].as_int() > 0 || users.size() < 40)) users.push_back(f["id"].as_int());
    links("https://thumbnails.roblox.com/v1/users/avatar-headshot?size=150x150&format=Png&isCircular=false&userIds=" +
              ids_csv(users, 0, 100), "u:");
    {
        std::vector<int64_t> me = {res["user"]["id"].as_int()};
        Json r10_ = get("https://thumbnails.roblox.com/v1/users/avatar?size=420x420&format=Png&isCircular=false&userIds=" + ids_csv(me, 0, 1));
        for (auto& d : r10_["data"].arr())
            if (!d["imageUrl"].str().empty()) jobs.push_back({"body", d["imageUrl"].str(), "body.png"});
    }
    std::set<int64_t> unis;
    for (auto& g : res["badges"]["games"].arr()) unis.insert(g["id"].as_int());
    for (auto& g : res["favorites"].arr()) unis.insert(g["id"].as_int());
    for (auto& g : res["made"].arr()) unis.insert(g["id"].as_int());
    for (auto& g : res["now"]["games"].arr())
        if (g.contains("universe")) unis.insert(g["universe"].as_int());
    std::vector<int64_t> uv(unis.begin(), unis.end());
    for (size_t i = 0; i < uv.size(); i += 100)
        links("https://thumbnails.roblox.com/v1/games/icons?size=150x150&format=Png&isCircular=false&returnPolicy=PlaceHolder&universeIds=" +
                  ids_csv(uv, i, 100), "g:");
    std::vector<int64_t> gv;
    for (auto& g : res["groups"].arr())
        if (gv.size() < 50) gv.push_back(g["id"].as_int());
    if (!gv.empty())
        links("https://thumbnails.roblox.com/v1/groups/icons?size=150x150&format=Png&isCircular=false&groupIds=" + ids_csv(gv, 0, 50),
              "o:");
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < 6; ++t)
        pool.emplace_back([&] {
            for (;;) {
                size_t i = next++;
                if (i >= jobs.size() || stop_evt_.is_set()) return;
                try {
                    auto r = net::get(jobs[i].url, {{"User-Agent", BROWSER_UA}}, 10000);
                    if (r.status == 200 && !r.body.empty() && write_file(folder / jobs[i].name, r.body)) jobs[i].ok = true;
                } catch (...) {
                }
            }
        });
    for (auto& t : pool) t.join();
    Json imgs = Json::object();
    for (auto& j : jobs)
        if (j.ok) imgs[j.key] = j.name;
    res["imgs"] = imgs;
}

}
