#include "games/free_games.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"

namespace ly::games {

namespace {

const net::Headers UA = {{"User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) Yoizentra"},
                         {"Accept-Language", "en-US,en;q=0.8"}};

std::string html_unescape(std::string s) {
    static const std::pair<const char*, const char*> ents[] = {
        {"&amp;", "&"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}};
    for (auto& [a, b] : ents) s = replace_all(s, a, b);
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '&' && i + 2 < s.size() && s[i + 1] == '#') {
            size_t e = s.find(';', i);
            if (e != std::string::npos && e - i < 10) {
                try {
                    bool hex = s[i + 2] == 'x' || s[i + 2] == 'X';
                    unsigned long cp = std::stoul(s.substr(i + (hex ? 3 : 2), e - i - (hex ? 3 : 2)), nullptr, hex ? 16 : 10);
                    append_utf8(out, static_cast<char32_t>(cp));
                    i = e;
                    continue;
                } catch (...) {
                }
            }
        }
        out += s[i];
    }
    return out;
}

std::string attr(const std::string& block, const std::string& name) {
    std::string pat = name + "=\"";
    size_t p = block.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    size_t e = block.find('"', p);
    return e == std::string::npos ? "" : html_unescape(block.substr(p, e - p));
}

std::string between(const std::string& s, const std::string& a, const std::string& b) {
    size_t p = s.find(a);
    if (p == std::string::npos) return "";
    p += a.size();
    size_t e = s.find(b, p);
    return e == std::string::npos ? "" : s.substr(p, e - p);
}

int64_t to_i(const std::string& s) {
    try {
        return s.empty() ? 0 : std::stoll(s);
    } catch (...) {
        return 0;
    }
}

std::string b64url_decode(std::string s) {
    for (auto& ch : s) {
        if (ch == '-') ch = '+';
        else if (ch == '_') ch = '/';
    }
    static int T[256];
    static bool init = false;
    if (!init) {
        std::fill(std::begin(T), std::end(T), -1);
        const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) T[static_cast<unsigned char>(a[i])] = i;
        init = true;
    }
    std::string out;
    int val = 0, bits = -8;
    for (unsigned char c : s) {
        if (T[c] < 0) continue;
        val = (val << 6) + T[c];
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<char>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

Json jwt_payload(const std::string& jwt_in) {
    std::string jwt = jwt_in;
    if (size_t t = jwt.find('~'); t != std::string::npos) jwt = jwt.substr(t + 1);
    auto parts = split(jwt, ".");
    Json j;
    if (parts.size() >= 2) Json::try_parse(b64url_decode(parts[1]), j);
    return j;
}

}

Json FreeGame::to_json() const {
    Json j = Json::object();
    j["store"] = store;
    j["key"] = key;
    j["title"] = title;
    j["url"] = url;
    j["image"] = image;
    j["kind"] = kind;
    if (!ns.empty()) j["ns"] = ns;
    if (!offer.empty()) j["offer"] = offer;
    if (appid) j["appid"] = appid;
    if (subid) j["subid"] = subid;
    if (base_appid) j["base"] = base_appid;
    if (starts > 0) j["starts"] = starts;
    if (ends > 0) j["ends"] = ends;
    if (!was.empty()) j["was"] = was;
    if (upcoming) j["upcoming"] = true;
    return j;
}

FreeGame FreeGame::from_json(const Json& j) {
    FreeGame g;
    g.store = j["store"].str();
    g.key = j["key"].str();
    g.title = j["title"].str();
    g.url = j["url"].str();
    g.image = j["image"].str();
    g.kind = j["kind"].str("game");
    g.ns = j["ns"].str();
    g.offer = j["offer"].str();
    g.appid = j["appid"].as_int();
    g.subid = j["subid"].as_int();
    g.base_appid = j["base"].as_int();
    g.starts = j["starts"].as_num();
    g.ends = j["ends"].as_num();
    g.was = j["was"].str();
    g.upcoming = j["upcoming"].truthy();
    return g;
}

std::string country() {
    wchar_t buf[8] = {};
    GEOID id = GetUserGeoID(GEOCLASS_NATION);
    if (id != GEOID_NOT_AVAILABLE && GetGeoInfoW(id, GEO_ISO2, buf, 8, 0) > 0) {
        std::string s = narrow(buf);
        if (s.size() == 2) return upper(s);
    }
    return "US";
}

fs::path state_path() { return data_dir() / L"games.json"; }

std::string jwt_field(const std::string& jwt, const std::string& field) { return jwt_payload(jwt)[field].str(); }

std::string epic_checkout_url(const FreeGame& g) {
    return "https://www.epicgames.com/store/purchase?highlightColor=0078f2&offers=1-" + g.ns + "-" + g.offer +
           "&orderId&purchaseToken&showNavigation=true";
}

std::vector<FreeGame> epic_free(const std::string& cc) {
    auto r = net::get("https://store-site-backend-static-ipv4.ak.epicgames.com/freeGamesPromotions?locale=en-US&country=" + cc +
                          "&allowCountries=" + cc,
                      UA, 20000);
    if (!r.ok()) throw std::runtime_error("Epic answered " + std::to_string(r.status));
    Json j = r.json();
    const Json& els = j["data"]["Catalog"]["searchStore"]["elements"];
    double now = unix_now();
    std::vector<FreeGame> out;
    for (const Json& e : els.arr()) {
        FreeGame g;
        g.store = "epic";
        g.title = e["title"].str();
        g.ns = e["namespace"].str();
        g.offer = e["id"].str();
        if (g.ns.empty() || g.offer.empty() || g.title.empty()) continue;
        g.key = "epic:" + g.ns + ":" + g.offer;
        std::string type = e["offerType"].str();
        g.kind = (type == "DLC" || type == "ADD_ON") ? "dlc" : "game";
        g.was = e["price"]["totalPrice"]["fmtPrice"]["originalPrice"].str();
        if (g.was == "0") g.was.clear();
        for (const char* want : {"OfferImageWide", "DieselStoreFrontWide", "Thumbnail", "OfferImageTall"}) {
            for (const Json& k : e["keyImages"].arr())
                if (k["type"].str() == want && g.image.empty()) g.image = k["url"].str();
        }
        std::string slug;
        for (const Json& m : e["offerMappings"].arr())
            if (slug.empty()) slug = m["pageSlug"].str();
        for (const Json& m : e["catalogNs"]["mappings"].arr())
            if (slug.empty()) slug = m["pageSlug"].str();
        if (slug.empty()) slug = e["productSlug"].str();
        if (slug.empty()) slug = e["urlSlug"].str();
        if (size_t h = slug.find("/home"); h != std::string::npos) slug = slug.substr(0, h);
        g.url = slug.empty() ? "https://store.epicgames.com/en-US/free-games" : "https://store.epicgames.com/en-US/p/" + slug;

        const Json& promos = e["promotions"];
        bool now_free = false, soon_free = false;
        for (const Json& grp : promos["promotionalOffers"].arr())
            for (const Json& o : grp["promotionalOffers"].arr()) {
                double a = parse_iso(o["startDate"].str()), b = parse_iso(o["endDate"].str());
                if (o["discountSetting"]["discountPercentage"].as_int(-1) == 0 && !(a > now) && !(b < now)) {
                    now_free = true;
                    g.starts = std::isnan(a) ? 0 : a;
                    g.ends = std::isnan(b) ? 0 : b;
                }
            }
        if (now_free && e["price"]["totalPrice"]["discountPrice"].as_int(0) != 0) now_free = false;
        if (!now_free)
            for (const Json& grp : promos["upcomingPromotionalOffers"].arr())
                for (const Json& o : grp["promotionalOffers"].arr()) {
                    double a = parse_iso(o["startDate"].str()), b = parse_iso(o["endDate"].str());
                    if (o["discountSetting"]["discountPercentage"].as_int(-1) == 0 && !soon_free) {
                        soon_free = true;
                        g.starts = std::isnan(a) ? 0 : a;
                        g.ends = std::isnan(b) ? 0 : b;
                    }
                }
        if (!now_free && !soon_free) continue;
        g.upcoming = !now_free;
        out.push_back(std::move(g));
    }
    return out;
}

std::vector<FreeGame> steam_free(const std::string& cc) {
    auto r = net::get("https://store.steampowered.com/search/results/?query&start=0&count=100&maxprice=free&specials=1"
                      "&infinite=1&l=english&cc=" + lower(cc),
                      UA, 20000);
    if (!r.ok()) throw std::runtime_error("Steam answered " + std::to_string(r.status));
    std::string html = r.json()["results_html"].str();
    struct Row {
        int64_t app = 0, sub = 0;
        std::string title, href;
    };
    std::vector<Row> rows;
    size_t p = 0;
    while ((p = html.find("<a ", p)) != std::string::npos) {
        size_t e = html.find("</a>", p);
        if (e == std::string::npos) break;
        std::string block = html.substr(p, e - p);
        p = e;
        if (block.find("search_result_row") == std::string::npos) continue;
        if (!attr(block, "data-ds-bundleid").empty()) continue;
        std::string apps = attr(block, "data-ds-appid"), subs = attr(block, "data-ds-packageid");
        if (apps.find(',') != std::string::npos) continue;
        bool full = block.find("-100%") != std::string::npos || block.find("data-discount=\"100\"") != std::string::npos;
        if (!full) continue;
        Row row;
        row.app = to_i(apps);
        row.sub = to_i(subs);
        row.title = html_unescape(trim(between(block, "<span class=\"title\">", "</span>")));
        row.href = attr(block, "href");
        if (row.app) rows.push_back(row);
    }

    std::vector<FreeGame> out;
    std::set<int64_t> seen;
    for (auto& row : rows) {
        if (!seen.insert(row.app).second) continue;
        FreeGame g;
        g.store = "steam";
        g.appid = row.app;
        g.subid = row.sub;
        g.title = row.title;
        g.url = "https://store.steampowered.com/app/" + std::to_string(row.app) + "/";
        g.image = "https://shared.cloudflare.steamstatic.com/store_item_assets/steam/apps/" + std::to_string(row.app) + "/header.jpg";
        try {
            auto d = net::get("https://store.steampowered.com/api/appdetails?appids=" + std::to_string(row.app) +
                                  "&l=english&cc=" + lower(cc),
                              UA, 15000);
            Json dj = d.json();
            const Json& data = dj[std::to_string(row.app)]["data"];
            if (data.is_object()) {
                if (data["type"].str() == "dlc") g.kind = "dlc";
                else if (!data["type"].str().empty() && data["type"].str() != "game") g.kind = data["type"].str();
                if (g.title.empty()) g.title = data["name"].str();
                if (!data["header_image"].str().empty()) g.image = data["header_image"].str();
                g.base_appid = data["fullgame"]["appid"].is_string() ? to_i(data["fullgame"]["appid"].str())
                                                                      : data["fullgame"]["appid"].as_int();
                g.was = data["price_overview"]["initial_formatted"].str();
                if (!g.subid)
                    for (const Json& grp : data["package_groups"].arr())
                        for (const Json& s : grp["subs"].arr())
                            if (!g.subid && s["price_in_cents_with_discount"].as_int(-1) == 0) g.subid = s["packageid"].as_int();
            }
        } catch (...) {
        }
        if (!g.subid || g.title.empty()) continue;
        g.key = "steam:" + std::to_string(g.subid);
        out.push_back(std::move(g));
        Sleep(300);
    }
    return out;
}

bool send_webhook(const std::string& url_in, const std::string& headline, const FreeGame* g, std::string& err) {
    std::string url = trim(url_in);
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
        err = "The webhook URL must start with https://";
        return false;
    }
    bool discord = contains(url, "discord.com/api/webhooks") || contains(url, "discordapp.com/api/webhooks");
    std::string store = g ? (g->store == "steam" ? "Steam" : "Epic Games") : "";
    Json body = Json::object();
    if (discord) {
        body["username"] = "Yoizentra";
        if (!g) {
            body["content"] = headline;
        } else {
            Json em = Json::object();
            Json author = Json::object();
            author["name"] = headline;
            em["author"] = author;
            em["title"] = g->title;
            em["url"] = g->url;
            em["color"] = g->store == "steam" ? 0x1B9DF0 : 0x8A8A8A;
            Json fields = Json::array();
            auto field = [&](const std::string& n, const std::string& v) {
                if (v.empty()) return;
                Json f = Json::object();
                f["name"] = n;
                f["value"] = v;
                f["inline"] = true;
                fields.push_back(f);
            };
            field("Store", store);
            field("Type", g->kind == "dlc" ? "DLC" : g->kind == "game" ? "Game" : g->kind);
            field("Normal price", g->was);
            if (g->ends > 0) field("Free until", "<t:" + std::to_string(static_cast<int64_t>(g->ends)) + ":f>");
            if (!fields.empty()) em["fields"] = fields;
            if (!g->image.empty()) {
                Json im = Json::object();
                im["url"] = g->image;
                em["image"] = im;
            }
            Json ft = Json::object();
            ft["text"] = "Yoizentra";
            em["footer"] = ft;
            em["timestamp"] = utc_time_str("%Y-%m-%dT%H:%M:%SZ", unix_now());
            Json ems = Json::array();
            ems.push_back(em);
            body["embeds"] = ems;
        }
    } else {
        std::string msg = g ? headline + ": " + g->title + " (" + store + ") " + g->url : headline;
        body["text"] = msg;
        body["content"] = msg;
        if (g) {
            body["event"] = headline;
            body["store"] = g->store;
            body["title"] = g->title;
            body["url"] = g->url;
            body["image"] = g->image;
            body["kind"] = g->kind;
        }
    }
    try {
        auto r = net::send_json("POST", url, body, UA, 12000);
        if (r.ok()) return true;
        err = "The webhook answered " + std::to_string(r.status);
        std::string b = trim(r.body);
        if (!b.empty()) err += ": " + ellipsize(b, 120);
    } catch (const std::exception& e) {
        err = std::string("Couldn't reach the webhook: ") + e.what();
    }
    return false;
}

}
