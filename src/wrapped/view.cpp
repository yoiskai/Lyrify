#include "wrapped/view.h"

#include <algorithm>
#include <map>

#include "wrapped/util.h"

namespace ly::wrapped {

Json wrapped_view(const Json& raw, const std::set<std::string>& hid, const Json& vlog) {
    Json w = raw;
    Json people = Json::array();
    for (auto& p : raw["people"].arr())
        if (!hid.count(p["id"].str())) people.push_back(p);
    w["people"] = people;
    if (raw["v"].as_int(1) < 2) {
        for (auto& p : raw["people"].arr()) {
            if (!hid.count(p["id"].str())) continue;
            w["dm_total"] = std::max<int64_t>(0, w["dm_total"].as_int() - p["mine"].as_int());
            w["total"] = std::max<int64_t>(0, w["total"].as_int() - p["mine"].as_int());
            w["received_dm"] = std::max<int64_t>(0, w["received_dm"].as_int() - p["theirs"].as_int());
        }
    }
    Json fl = Json::array();
    for (auto& f : raw["friends_list"].arr())
        if (!hid.count(f["id"].str())) fl.push_back(f);
    w["friends_list"] = fl;
    Json fun = raw["fun"].is_object() ? raw["fun"] : Json::object();
    for (const char* k : {"mentions", "replied"}) {
        Json a = Json::array();
        for (auto& x : raw["fun"][k].arr())
            if (!hid.count(x[size_t(0)].str())) a.push_back(x);
        fun[k] = a;
    }
    w["fun"] = fun;
    Json users = Json::object();
    for (auto& [k, v] : raw["users"].items())
        if (!hid.count(k)) users[k] = v;
    for (auto& p : people.arr()) {
        std::string id = p["id"].str();
        if (users.contains(id)) continue;
        Json o = Json::object();
        o["name"] = p["name"].str();
        o["username"] = p["username"].str();
        o["avatar"] = p["avatar"].str();
        users[id] = o;
    }
    const Json& calls = raw["calls"];
    std::vector<std::string> order;
    std::map<std::string, std::pair<double, double>> together;
    auto tog = [&](const std::string& uid) -> std::pair<double, double>& {
        if (!together.count(uid)) order.push_back(uid);
        return together[uid];
    };
    for (auto& [uid, secs] : calls["with"].items())
        if (!hid.count(uid)) tog(uid).first += secs.as_num();
    double vsecs = 0, valone = 0, vm = 0, vd = 0, vs = 0, vv = 0;
    int64_t vdays = 0;
    Counter vguild, vchan;
    Json by_day = Json::object();
    Json sessions = Json::array();
    Json vnow;
    Json start;
    const Json& vguilds = vlog["guilds"];
    const Json& vchans = vlog["chans"];
    if (vlog.is_object()) {
        start = vlog["start"];
        vnow = vlog["now"];
        std::string first_day = day_key(raw["since"].as_num(0));
        for (auto& [day, D] : vlog["days"].items()) {
            if (day < first_day) continue;
            if (D["t"].truthy()) ++vdays;
            by_day[day] = D["t"].as_num();
            valone += D["alone"].as_num();
            vm += D["m"].as_num();
            vd += D["d"].as_num();
            vs += D["s"].as_num();
            vv += D["v"].as_num();
            vsecs += D["t"].as_num();
            for (auto& [g, s] : D["g"].items()) vguild.add(g, s.as_num());
            for (auto& [c, s] : D["c"].items()) vchan.add(c, s.as_num());
            for (auto& [uid, s] : D["w"].items())
                if (!hid.count(uid)) tog(uid).second += s.as_num();
        }
        double since = raw["since"].as_num(0);
        for (auto& s : vlog["sessions"].arr())
            if (s["s"].as_num() >= since) sessions.push_back(s);
        for (auto& [uid, u] : vlog["users"].items()) {
            if (hid.count(uid) || users.contains(uid)) continue;
            Json o = Json::object();
            o["name"] = u["n"].str().empty() ? std::string("?") : u["n"].str();
            o["username"] = u["u"].str();
            o["avatar"] = u["a"].str();
            users[uid] = o;
        }
        if (vnow.is_object()) {
            Json with = Json::array();
            for (auto& u : vnow["with"].arr())
                if (!hid.count(u.str())) with.push_back(u);
            vnow["with"] = with;
        }
    }
    Json longest_s;
    double best = -1;
    for (auto& s : sessions.arr()) {
        double d = s["e"].as_num() - s["s"].as_num();
        if (d > best) {
            best = d;
            longest_s = s;
        }
    }
    Json v = Json::object();
    v["call_secs"] = calls["secs"].as_num();
    v["calls"] = calls["n"].as_int();
    v["missed_me"] = calls["missed_me"].as_int();
    v["missed_them"] = calls["missed_them"].as_int();
    v["call_months"] = calls["months"].is_object() ? calls["months"] : Json::object();
    v["longest_call"] = calls["longest"];
    v["server_secs"] = vsecs;
    v["alone"] = valone;
    v["muted"] = vm;
    v["deaf"] = vd;
    v["stream"] = vs;
    v["video"] = vv;
    v["vc_days"] = vdays;
    v["tracked_since"] = start;
    v["by_day"] = by_day;
    v["now"] = vnow;
    v["sessions"] = static_cast<int64_t>(sessions.size());
    v["longest_session"] = longest_s;
    Json gl = Json::array();
    for (auto& [gid, secs] : vguild.most_common(12)) {
        Json r = Json::array();
        r.push_back(gid);
        std::string n = vguilds[gid]["n"].str();
        r.push_back(n.empty() ? std::string("a server") : n);
        r.push_back(secs);
        gl.push_back(r);
    }
    v["guilds"] = gl;
    Json cl = Json::array();
    for (auto& [cid, secs] : vchan.most_common(12)) {
        Json r = Json::array();
        r.push_back(cid);
        std::string n = vchans[cid]["n"].str();
        r.push_back(n.empty() ? std::string("voice") : n);
        r.push_back(vguilds[vchans[cid]["g"].str()]["n"].str());
        r.push_back(secs);
        cl.push_back(r);
    }
    v["chans"] = cl;
    std::vector<Json> with;
    for (auto& uid : order) {
        auto [a, b] = together[uid];
        if (a + b < 60) continue;
        Json x = users.contains(uid) ? users[uid] : Json::object();
        if (!x.contains("name")) x["name"] = "?";
        x["id"] = uid;
        x["calls"] = a;
        x["server"] = b;
        x["total"] = a + b;
        with.push_back(std::move(x));
    }
    std::stable_sort(with.begin(), with.end(),
                     [](const Json& x, const Json& y) { return x["total"].as_num() > y["total"].as_num(); });
    v["with"] = Json(Json::Array(with.begin(), with.end()));
    v["total"] = v["call_secs"].as_num() + vsecs;
    w["voice"] = v;
    w["users"] = users;
    return w;
}

}
