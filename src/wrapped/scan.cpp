#include "wrapped/scan.h"

#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <thread>
#include <tuple>

#include "core/app_info.h"
#include "core/paths.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "net/http.h"
#include "wrapped/textscan.h"
#include "wrapped/util.h"

namespace ly::wrapped {

namespace {

struct Interrupted {};

std::string ym(const std::tm& t) {
    char b[16];
    std::snprintf(b, sizeof b, "%04d-%02d", t.tm_year + 1900, t.tm_mon + 1);
    return b;
}

int wday_mon0(const std::tm& t) { return (t.tm_wday + 6) % 7; }

uint64_t to_u64(const std::string& s) {
    try {
        return s.empty() ? 0 : std::stoull(s);
    } catch (...) {
        return 0;
    }
}

Json user_entry(const Json& u) {
    Json o = Json::object();
    o["name"] = user_label(u);
    o["username"] = u["username"].str();
    o["avatar"] = u["avatar"].str();
    return o;
}

bool ends_with(const std::string& s, const char* suf) {
    size_t n = std::strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

std::vector<std::string> urls_in(const std::string& text) {
    std::vector<std::string> out;
    size_t i = 0;
    while ((i = text.find("http", i)) != std::string::npos) {
        size_t a = i;
        if (text.compare(i, 8, "https://") == 0) i += 8;
        else if (text.compare(i, 7, "http://") == 0) i += 7;
        else {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < text.size() && !std::isspace(static_cast<unsigned char>(text[j])) && text[j] != '<' && text[j] != '>')
            ++j;
        if (j > i) out.push_back(text.substr(a, j - a));
        i = j;
    }
    return out;
}

std::pair<std::string, std::string> host_path(const std::string& url) {
    size_t a = url.find("://");
    a = a == std::string::npos ? 0 : a + 3;
    size_t e = url.find_first_of("?#", a);
    std::string hp = url.substr(a, e == std::string::npos ? std::string::npos : e - a);
    size_t sl = hp.find('/');
    std::string h = lower(hp.substr(0, sl)), path = sl == std::string::npos ? "" : hp.substr(sl);
    h = h.substr(0, h.find(':'));
    if (h.rfind("www.", 0) == 0) h = h.substr(4);
    return {h, path};
}

std::string embed_pic(const Json& e) {
    for (const char* k : {"thumbnail", "image"})
        for (const char* u : {"proxy_url", "url"}) {
            std::string v = e[k][u].str();
            if (!v.empty()) return v;
        }
    return "";
}

class MsgStats {
public:
    MsgStats(std::string me, const std::set<std::string>& hidden) : me_(std::move(me)), hid_(hidden) {}
    Json users = Json::object();

    void add(const Json& m, double ts, const std::string& where, bool server) {
        const std::string& content = m["content"].as_str();
        std::tm lt = local_tm(ts);
        size_t clen = u8len(content);
        ++n_;
        chars_ += static_cast<int64_t>(clen);
        hours_[lt.tm_hour] += 1;
        wdays_[wday_mon0(lt)] += 1;
        std::string mk = ym(lt);
        months_[mk] += 1;
        char dk[16];
        std::snprintf(dk, sizeof dk, "%s-%02d", mk.c_str(), lt.tm_mday);
        dates_[dk] += 1;
        if (!content.empty()) {
            auto em = find_emoji(content);
            if (!em.empty()) {
                for (auto& e : em) emoji_.add(e);
                c_.add("emoji_msgs");
            }
            if (has_laugh(content)) c_.add("laughs");
            if (content.find('?') != std::string::npos) c_.add("questions");
            auto hosts = url_hosts(content);
            if (!hosts.empty()) {
                c_.add("links");
                for (auto h : hosts) {
                    h = lower(h);
                    h = h.substr(0, h.find(':'));
                    if (h.rfind("www.", 0) == 0) h = h.substr(4);
                    domains_.add(h);
                }
                for (auto& u : urls_in(content)) {
                    auto [h, path] = host_path(u);
                    bool gif = ends_with(h, "tenor.com") || ends_with(h, "giphy.com") || ends_with(lower(path), ".gif");
                    if (!gif || path.size() < 2) continue;
                    c_.add("gifs");
                    std::string key = h + path, pic;
                    for (auto& e : m["embeds"].arr())
                        if (e["url"].str() == u) pic = embed_pic(e);
                    if (pic.empty())
                        for (auto& e : m["embeds"].arr())
                            if (pic.empty() && (e["type"].str() == "gifv" || e["type"].str() == "image")) pic = embed_pic(e);
                    if (pic.empty() && ends_with(lower(path), ".gif")) pic = u;
                    gif_add(key, pic);
                }
            }
            for (auto& w : words_of(content)) words_.add(w);
            if (all_caps(strip_tokens(content))) c_.add("caps");
            if (longest_.is_null() || static_cast<int64_t>(clen) > longest_["len"].as_int()) {
                longest_ = Json::object();
                longest_["len"] = static_cast<int64_t>(clen);
                longest_["t"] = ts;
                longest_["where"] = where;
                longest_["text"] = u8_head(content, 400);
            }
        }
        if (first_.is_null() || ts < first_["t"].as_num()) {
            first_ = Json::object();
            first_["t"] = ts;
            first_["where"] = where;
            first_["text"] = u8_head(content, 240);
        }
        for (auto& a : m["attachments"].arr()) {
            c_.add("files");
            std::string ct = lower(a["content_type"].str()), fn = lower(a["filename"].str());
            bool img = ct.rfind("image/", 0) == 0;
            for (const char* e : {".png", ".jpg", ".jpeg", ".webp", ".gif"}) img = img || ends_with(fn, e);
            bool vid = ct.rfind("video/", 0) == 0;
            for (const char* e : {".mp4", ".mov", ".webm", ".mkv"}) vid = vid || ends_with(fn, e);
            if (img) {
                c_.add("images");
                if (ct == "image/gif" || ends_with(fn, ".gif")) {
                    c_.add("gifs");
                    std::string pic = a["proxy_url"].str();
                    if (pic.empty()) pic = a["url"].str();
                    gif_add("file:" + fn + ":" + std::to_string(a["size"].as_int()), pic);
                }
            } else if (vid) {
                c_.add("videos");
            }
        }
        const Json& stk = m["sticker_items"].truthy() ? m["sticker_items"] : m["stickers"];
        for (auto& s : stk.arr()) {
            std::string nm = s["name"].str(), id = id_of(s["id"]);
            std::string key = id.empty() ? "n:" + (nm.empty() ? std::string("sticker") : nm) : id;
            stickers_.add(key);
            auto& inf = sticker_info_[key];
            if (inf.first.empty()) inf = {nm.empty() ? std::string("sticker") : nm, s["format_type"].as_int(1)};
            c_.add("stickers");
        }
        if (m["flags"].as_int() & 8192) c_.add("voice_msgs");
        if (m["edited_timestamp"].truthy()) c_.add("edited");
        if (m["type"].as_int() == 19) {
            c_.add("replies");
            const Json& ref = m["referenced_message"]["author"];
            std::string rid = id_of(ref["id"]);
            if (server && !rid.empty() && rid != me_ && !hid_.count(rid) && !ref["bot"].truthy()) {
                replied_.add(rid);
                know(ref);
            }
        }
        if (server) {
            for (auto& u : m["mentions"].arr()) {
                std::string uid = id_of(u["id"]);
                if (!uid.empty() && uid != me_ && !hid_.count(uid) && !u["bot"].truthy()) {
                    mentions_.add(uid);
                    know(u);
                }
            }
        }
        int64_t got = 0;
        for (auto& r : m["reactions"].arr()) got += r["count"].as_int();
        if (got) {
            got_reacts_ += got;
            if (top_reacted_.is_null() || got > top_reacted_["n"].as_int()) {
                top_reacted_ = Json::object();
                top_reacted_["n"] = got;
                top_reacted_["t"] = ts;
                top_reacted_["where"] = where;
                top_reacted_["text"] = u8_head(content, 240);
            }
        }
    }

    void react(const Json& m) {
        for (auto& r : m["reactions"].arr()) {
            if (r["me"].truthy() || r["me_burst"].truthy()) {
                std::string k = reaction_key(r["emoji"]);
                if (!k.empty()) reacts_.add(k);
            }
        }
    }

    Json result() const {
        Json o = Json::object();
        std::set<std::string> days;
        for (auto& kv : dates_) days.insert(kv.first);
        auto [streak, streak_end] = days.empty() ? std::pair<int, std::string>{0, ""} : longest_streak(days);
        int64_t n = std::max<int64_t>(1, n_);
        o["exact"] = true;
        o["n"] = n_;
        Json h = Json::array(), d = Json::array();
        for (auto v : hours_) h.push_back(v);
        for (auto v : wdays_) d.push_back(v);
        o["hours"] = h;
        o["days"] = d;
        o["avg_len"] = n_ ? static_cast<int64_t>(std::llround(static_cast<double>(chars_) / n)) : 0;
        o["chars"] = chars_;
        o["words"] = top_list(words_, 40);
        o["unique_words"] = static_cast<int64_t>(words_.size());
        o["emoji"] = top_list(emoji_, 40);
        o["emoji_total"] = static_cast<int64_t>(emoji_.sum());
        o["emoji_unique"] = static_cast<int64_t>(emoji_.size());
        o["reacts"] = top_list(reacts_, 24);
        o["reacts_total"] = static_cast<int64_t>(reacts_.sum());
        o["got_reacts"] = got_reacts_;
        Json months = Json::array();
        for (auto& [k, v] : months_) {
            Json p = Json::array();
            p.push_back(k);
            p.push_back(v);
            months.push_back(p);
        }
        o["months"] = months;
        Json busiest;
        int64_t best = -1;
        for (auto& [k, v] : dates_)
            if (v > best) {
                best = v;
                busiest = Json::array();
                busiest.push_back(k);
                busiest.push_back(v);
            }
        o["busiest"] = busiest;
        o["active_days"] = static_cast<int64_t>(dates_.size());
        Json st = Json::array();
        st.push_back(streak);
        st.push_back(streak_end);
        o["streak"] = st;
        Json counts = Json::object();
        for (auto& [k, v] : c_.items()) counts[k] = static_cast<int64_t>(v);
        o["counts"] = counts;
        o["domains"] = top_list(domains_, 10);
        Json stk = Json::array();
        for (auto& [k, v] : stickers_.most_common(12)) {
            auto it = sticker_info_.find(k);
            Json e = Json::array();
            e.push_back(it != sticker_info_.end() ? it->second.first : k);
            e.push_back(static_cast<int64_t>(v));
            e.push_back(k.rfind("n:", 0) == 0 ? std::string() : k);
            e.push_back(it != sticker_info_.end() ? it->second.second : int64_t(1));
            stk.push_back(e);
        }
        o["stickers"] = stk;
        Json gifs = Json::array();
        for (auto& [k, v] : gifs_.most_common(12)) {
            Json e = Json::array();
            e.push_back(k);
            e.push_back(static_cast<int64_t>(v));
            auto it = gif_pic_.find(k);
            e.push_back(it != gif_pic_.end() ? it->second : std::string());
            gifs.push_back(e);
        }
        o["gif_top"] = gifs;
        o["mentions"] = top_list(mentions_, 12);
        o["replied"] = top_list(replied_, 12);
        o["longest"] = longest_;
        o["first"] = first_;
        o["top_reacted"] = top_reacted_;
        o["night_pct"] = (hours_[0] + hours_[1] + hours_[2] + hours_[3] + hours_[4]) * 100 / n;
        o["weekend_pct"] = (wdays_[5] + wdays_[6]) * 100 / n;
        return o;
    }

private:
    std::string me_;
    const std::set<std::string>& hid_;
    int64_t n_ = 0, chars_ = 0, got_reacts_ = 0;
    int64_t hours_[24] = {}, wdays_[7] = {};
    std::map<std::string, int64_t> months_, dates_;
    Counter emoji_, words_, reacts_, mentions_, replied_, domains_, stickers_, gifs_, c_;
    std::map<std::string, std::pair<std::string, int64_t>> sticker_info_;
    std::map<std::string, std::string> gif_pic_;
    Json longest_, first_, top_reacted_;

    void gif_add(const std::string& key, const std::string& pic) {
        gifs_.add(key);
        if (!pic.empty() && gif_pic_[key].empty()) gif_pic_[key] = pic;
    }

    void know(const Json& u) {
        std::string uid = id_of(u["id"]);
        if (!uid.empty() && !users.contains(uid)) users[uid] = user_entry(u);
    }
};

class Convo {
public:
    explicit Convo(std::string me) : me_(std::move(me)) {}
    Counter by, starts, call_with, call_months;
    int64_t calls = 0, missed_me = 0, missed_them = 0;
    double call_secs = 0;
    struct Call {
        double dur, ts;
        std::vector<std::string> parts;
    };
    std::optional<Call> longest_call;
    std::set<std::string> dates;
    std::map<std::string, std::vector<double>> gaps;
    std::map<std::string, Counter> emoji;
    std::optional<double> first_t, last_t;
    std::vector<std::tuple<double, std::string, std::string>> renames;

    void add(const Json& m, double ts) {
        int64_t typ = m["type"].as_int();
        std::string a = id_of(m["author"]["id"]);
        if (typ == 3) {
            call(m, ts, a);
            return;
        }
        if (typ == 4) {
            renames.emplace_back(ts, a, u8_head(m["content"].str(), 100));
            return;
        }
        if (!is_msg_type(typ)) return;
        by.add(a);
        if (!last_t) last_t = ts;
        first_t = ts;
        dates.insert(day_key(ts));
        auto em = find_emoji(m["content"].str());
        for (auto& e : em) emoji[a].add(e);
        if (newer_) {
            double gap = newer_->first - ts;
            if (gap > CONV_GAP) starts.add(newer_->second);
            else if (newer_->second != a) gaps[newer_->second].push_back(gap);
        }
        newer_ = std::make_pair(ts, a);
    }

    void finish() {
        if (newer_) starts.add(newer_->second);
    }

private:
    std::string me_;
    std::optional<std::pair<double, std::string>> newer_;

    void call(const Json& m, double ts, const std::string& a) {
        const Json& c = m["call"];
        std::vector<std::string> parts;
        for (auto& p : c["participants"].arr()) {
            std::string id = id_of(p);
            if (!id.empty()) parts.push_back(id);
        }
        bool me_in = std::find(parts.begin(), parts.end(), me_) != parts.end();
        if (!me_in) {
            if (a != me_) ++missed_me;
            return;
        }
        if (parts.size() < 2) {
            if (a == me_) ++missed_them;
            return;
        }
        double end = parse_iso(c["ended_timestamp"].str());
        if (std::isnan(end) || end <= 0) return;
        double dur = std::max(0.0, std::min(end - ts, 2 * 86400.0));
        ++calls;
        call_secs += dur;
        std::vector<std::string> others;
        for (auto& p : parts)
            if (p != me_) others.push_back(p);
        if (!longest_call || dur > longest_call->dur) longest_call = Call{dur, ts, others};
        for (auto& p : others) call_with.add(p, dur);
        call_months.add(ym(local_tm(ts)), dur);
    }
};

Json null_or(bool has, double v) { return has ? Json(v) : Json(); }

}

WrappedScan::WrappedScan(std::string token, int days, std::set<std::string> hidden, std::shared_ptr<ProfileBook> book,
                         Json voice, std::function<void(ScanMsg)> sink)
    : token_(trim(token)), days_(days), hidden_(std::move(hidden)), book_(std::move(book)), voice_(std::move(voice)),
      sink_(std::move(sink)) {}

void WrappedScan::start() {
    alive_ = true;
    auto self = shared_from_this();
    std::thread([self] {
        name_thread("wrapped scan");
        self->run();
        self->alive_ = false;
    }).detach();
}

void WrappedScan::progress(const std::string& label, bool force) {
    ++req_done_;
    double now = mono();
    if (force || now - last_post_ > 0.25) {
        last_post_ = now;
        ScanMsg m;
        m.total = std::max(req_total_, req_done_ + 1);
        m.done = req_done_;
        double rate = req_done_ / std::max(1.0, now - t0_);
        m.eta = (rate > 0 && req_done_ > 8) ? (m.total - req_done_) / rate : -1;
        m.label = label;
        m.msgs = msgs_;
        sink_(m);
    }
}

Json WrappedScan::get(const std::string& path, const std::vector<std::pair<std::string, std::string>>& params,
                      bool search) {
    std::string url = path;
    if (!params.empty()) url += "?" + net::query(params);
    return call(search ? "SEARCH" : "GET", url);
}

Json WrappedScan::call(const std::string& how, const std::string& path, const Json& body) {
    bool search = how == "SEARCH";
    std::string method = search ? "GET" : how;
    std::string url = std::string(DISCORD_API) + path;
    net::Headers headers = {{"Authorization", token_}, {"User-Agent", BROWSER_UA}};
    int tries = 0;
    while (tries < 40) {
        if (stop_evt_.is_set()) throw Interrupted{};
        ++tries;
        net::Response r;
        try {
            net::Request rq;
            rq.method = method;
            rq.url = url;
            rq.headers = headers;
            rq.timeout_ms = 25000;
            if (!body.is_null()) {
                rq.headers.emplace_back("Content-Type", "application/json");
                rq.body = body.dump();
            }
            r = net::send(rq);
        } catch (const net::NetError&) {
            if (stop_evt_.wait(std::min(30.0, 2.0 * tries))) throw Interrupted{};
            continue;
        }
        if (r.status == 401) throw AuthError("Discord rejected the token");
        if (r.status == 403 && method == "GET" && path.rfind("/users/@me", 0) == 0)
            throw std::runtime_error(refused_text(r.body));
        if (r.status == 403 || r.status == 404 || r.status == 400) return Json();
        if (r.status == 204) return Json::object();
        if (r.status == 429 || r.status == 202) {
            double wait = 2.0;
            Json j;
            if (Json::try_parse(r.body, j) && j.is_object()) wait = j["retry_after"].as_num(2.0);
            if (stop_evt_.wait(std::min(60.0, wait + 0.4))) throw Interrupted{};
            if (tries > 5) --tries;
            continue;
        }
        if (r.status >= 500) {
            if (stop_evt_.wait(std::min(30.0, 2.0 * tries))) throw Interrupted{};
            continue;
        }
        if (r.status >= 400) throw std::runtime_error("Discord returned HTTP " + std::to_string(r.status));
        if (r.header("X-RateLimit-Remaining") == "0") {
            double reset = 1;
            try {
                std::string ra = r.header("X-RateLimit-Reset-After");
                if (!ra.empty()) reset = std::stod(ra);
            } catch (...) {
            }
            stop_evt_.wait(std::min(30.0, reset + 0.15));
        }
        if (search) stop_evt_.wait(0.45);
        Json out;
        if (!Json::try_parse(r.body, out)) return Json();
        return out;
    }
    throw std::runtime_error("Discord kept refusing - try again later");
}

void WrappedScan::name_channels(Json& servers, Json& channels, size_t top) {
    std::map<std::string, std::string> known;
    auto name_of = [&](const std::string& cid) -> std::string {
        if (cid.empty()) return "";
        auto it = known.find(cid);
        if (it != known.end()) return it->second;
        const Json& voice = voice_;
        std::string nm = voice["chans"][cid]["n"].str();
        if (nm.empty()) nm = voice["tchans"][cid].str();
        if (nm.empty() && !stop_evt_.is_set()) {
            nm = get("/channels/" + cid)["name"].str();
            progress("Looking at channels\xE2\x80\xA6");
        }
        known[cid] = nm;
        return nm;
    };
    auto fill = [&](Json& ch) {
        if (!ch["name"].str().empty()) return;
        std::string nm = name_of(ch["id"].str());
        ch["name"] = nm.empty() ? std::string("unknown channel") : nm;
    };
    for (size_t i = 0; i < channels.size() && i < top; ++i) fill(channels[i]);
    for (auto& s : servers.arr())
        for (auto& ch : s["channels"].arr()) fill(ch);
    for (auto& ch : channels.arr())
        if (ch["name"].str().empty()) ch["name"] = std::string("unknown channel");
}

std::string WrappedScan::open_dm(const std::string& uid, Json* chan) {
    Json body = Json::object();
    Json rec = Json::array();
    rec.push_back(uid);
    body["recipients"] = std::move(rec);
    Json c = call("POST", "/users/@me/channels", body);
    std::string id = id_of(c["id"]);
    if (!id.empty()) {
        opened_.push_back(id);
        if (chan) *chan = std::move(c);
    }
    stop_evt_.wait(0.6);
    return id;
}

void WrappedScan::close_opened() {
    auto list = std::move(opened_);
    opened_.clear();
    for (auto& id : list) {
        try {
            net::Request rq;
            rq.method = "DELETE";
            rq.url = std::string(DISCORD_API) + "/channels/" + id + "?silent=true";
            rq.headers = {{"Authorization", token_}, {"User-Agent", BROWSER_UA}};
            rq.timeout_ms = 15000;
            auto r = net::send(rq);
            if (r.status == 429) {
                Json j;
                double w = 2;
                if (Json::try_parse(r.body, j) && j.is_object()) w = j["retry_after"].as_num(2.0);
                sleep_s(std::min(30.0, w + 0.3));
                net::send(rq);
            }
        } catch (...) {
        }
        sleep_s(0.35);
    }
}

int64_t WrappedScan::count(const std::string& cid) {
    Json d = get("/channels/" + cid + "/messages/search", {{"min_id", std::to_string(min_id_)}}, true);
    return d["total_results"].as_int();
}

WrappedScan::Page WrappedScan::search_page(const std::string& gid, const std::string& max_id) {
    std::vector<std::pair<std::string, std::string>> params = {{"author_id", target_.empty() ? me_id_ : target_},
                                                               {"min_id", std::to_string(min_id_)},
                                                               {"include_nsfw", "true"},
                                                               {"sort_by", "timestamp"},
                                                               {"sort_order", "desc"}};
    if (!max_id.empty()) params.emplace_back("max_id", max_id);
    Json data = get("/guilds/" + gid + "/messages/search", params, true);
    Page p;
    for (auto& group : data["messages"].arr()) {
        if (!group.is_array() || group.empty()) continue;
        const Json* pick = &group[size_t(0)];
        for (auto& x : group.arr())
            if (x["hit"].truthy()) {
                pick = &x;
                break;
            }
        p.msgs.push_back(*pick);
    }
    for (auto& t : data["threads"].arr()) {
        std::string id = id_of(t["id"]);
        if (!id.empty()) p.threads.emplace_back(id, t["name"].str());
    }
    p.total = data["total_results"].as_int();
    return p;
}

void WrappedScan::read(const std::string& cid, const std::string& label,
                       const std::function<void(const Json&, double)>& fn) {
    std::string before;
    for (;;) {
        std::vector<std::pair<std::string, std::string>> params = {{"limit", "100"}};
        if (!before.empty()) params.emplace_back("before", before);
        Json batch = get("/channels/" + cid + "/messages", params);
        progress(label);
        if (!batch.is_array() || batch.empty()) return;
        for (auto& m : batch.arr()) {
            std::string id = id_of(m["id"]);
            if (to_u64(id) < min_id_) return;
            ++msgs_;
            fn(m, snowflake_time(id));
        }
        before = id_of(batch.arr().back()["id"]);
        if (batch.size() < 100) return;
    }
}

void WrappedScan::run() {
    t0_ = mono();
    Json res;
    ScanMsg out;
    struct Closer {
        WrappedScan* s;
        ~Closer() { s->close_opened(); }
    } closer{this};
    try {
        res = target_.empty() ? scan() : person();
    } catch (const Interrupted&) {
        out.kind = ScanMsg::Stopped;
        sink_(out);
        return;
    } catch (const AuthError& e) {
        out.kind = ScanMsg::Error;
        out.error = e.what();
        sink_(out);
        return;
    } catch (const std::exception& e) {
        out.kind = ScanMsg::Error;
        out.error = u8_head(e.what()[0] ? e.what() : "error", 160);
        sink_(out);
        return;
    }
    if (target_.empty()) {
        write_atomic(wrapped_path(), res.dump());
        if (book_) book_->save();
    }
    out.kind = ScanMsg::Done;
    out.result = std::make_shared<const Json>(std::move(res));
    sink_(out);
}

Json WrappedScan::scan() {
    double now = unix_now();
    double since = now - days_ * 86400.0;
    min_id_ = snowflake_at(since);
    {
        ScanMsg m;
        m.done = 0;
        m.total = 1;
        m.label = "Reading your account\xE2\x80\xA6";
        sink_(m);
    }
    Json me = get("/users/@me");
    me_id_ = id_of(me["id"]);
    if (me_id_.empty()) throw AuthError("Discord didn't return your account");
    if (days_ <= 0) {
        since = snowflake_time(me_id_);
        days_ = std::max(1, static_cast<int>((now - since) / 86400.0) + 1);
        min_id_ = snowflake_at(since);
    }
    Json guilds = get("/users/@me/guilds", {{"limit", "200"}});
    Json chans = get("/users/@me/channels");
    Json rels = get("/users/@me/relationships");
    auto& hid = hidden_;
    auto* book = book_.get();
    Json friends = Json::object();
    for (auto& r : rels.arr()) {
        const Json& u = r["user"];
        std::string uid = id_of(u["id"]);
        if (r["type"].as_int() == 1 && !uid.empty()) {
            Json f = Json::object();
            f["id"] = uid;
            f["name"] = user_label(u);
            f["username"] = u["username"].str();
            f["avatar"] = u["avatar"].str();
            double s = parse_iso(r["since"].str());
            f["since"] = std::isnan(s) ? Json() : Json(s);
            f["nick"] = r["nickname"].str();
            friends[uid] = std::move(f);
            if (book) book->observe(u, {}, now);
        }
    }
    if (book) book->observe(me, {}, now);
    Json users = Json::object();
    auto know = [&](const Json& u) {
        std::string uid = id_of(u["id"]);
        if (u.is_object() && !uid.empty() && !hid.count(uid) && !users.contains(uid)) users[uid] = user_entry(u);
    };

    {
        std::set<std::string> have;
        for (auto& c : chans.arr())
            if (c["type"].as_int() == 1 && c["recipients"].size() == 1) have.insert(id_of(c["recipients"][size_t(0)]["id"]));
        std::vector<std::string> missing;
        for (auto& [uid, f] : friends.items())
            if (!have.count(uid) && !hid.count(uid)) missing.push_back(uid);
        if (!chans.is_array()) chans = Json::array();
        req_total_ = static_cast<int64_t>(missing.size()) + 4;
        size_t k = 0;
        for (auto& uid : missing) {
            Json ch;
            open_dm(uid, &ch);
            ++k;
            progress("Opening chats with friends (" + std::to_string(k) + " of " + std::to_string(missing.size()) +
                     ")\xE2\x80\xA6");
            if (ch.is_object() && !id_of(ch["id"]).empty()) chans.push_back(std::move(ch));
        }
    }
    std::vector<const Json*> recent;
    for (auto& c : chans.arr()) {
        int64_t t = c["type"].as_int(-1);
        if ((t == 1 || t == 3) && snowflake_time(c["last_message_id"]) >= since) recent.push_back(&c);
    }
    std::stable_sort(recent.begin(), recent.end(), [](const Json* a, const Json* b) {
        return to_u64(id_of((*a)["last_message_id"])) > to_u64(id_of((*b)["last_message_id"]));
    });
    std::vector<const Json*> dms, groups;
    int64_t skipped = 0;
    for (auto* c : recent) {
        const Json& rec = (*c)["recipients"];
        bool dm = (*c)["type"].as_int() == 1;
        for (auto& u : rec.arr()) {
            know(u);
            if (book && dm) book->observe(u, {}, now);
        }
        if (dm) {
            if (rec.empty() || hid.count(id_of(rec[size_t(0)]["id"])) || rec[size_t(0)]["bot"].truthy()) {
                ++skipped;
                continue;
            }
            dms.push_back(c);
        } else {
            groups.push_back(c);
        }
    }

    req_total_ = static_cast<int64_t>(dms.size() + groups.size() + guilds.size()) + 8;
    std::map<std::string, int64_t> est;
    for (auto* list : {&dms, &groups})
        for (auto* c : *list) {
            est[id_of((*c)["id"])] = count(id_of((*c)["id"]));
            progress("Planning the scan\xE2\x80\xA6");
        }
    std::map<std::string, Page> first;
    for (auto& g : guilds.arr()) {
        first[id_of(g["id"])] = search_page(id_of(g["id"]), "");
        progress("Planning the scan\xE2\x80\xA6");
    }
    int64_t plan = req_done_ + 16;
    for (auto& [k, n] : est) plan += n / 100 + 1;
    for (auto& [k, p] : first) {
        plan += std::max<int64_t>(0, (p.total + 24) / 25 - 1);
        if (p.total) plan += 1;
    }
    req_total_ = plan;

    MsgStats st(me_id_, hid);
    const std::string me_id = me_id_;
    auto reader = [&](Convo& cv, const std::string& where) {
        return [&cv, &st, me_id, where](const Json& m, double ts) {
            cv.add(m, ts);
            st.react(m);
            if (id_of(m["author"]["id"]) == me_id && is_msg_type(m["type"].as_int())) st.add(m, ts, where, false);
        };
    };

    Json people = Json::array();
    Counter all_calls, call_months;
    int64_t call_n = 0, missed_me = 0, missed_them = 0;
    double call_secs = 0;
    std::optional<Convo::Call> longest;
    for (auto* c : dms) {
        const Json& u = (*c)["recipients"][size_t(0)];
        std::string name = user_label(u), uid = id_of(u["id"]);
        Convo cv(me_id);
        read(id_of((*c)["id"]), "DMs with " + name, reader(cv, "DM \xC2\xB7 " + name));
        cv.finish();
        double mine = cv.by.get(me_id), them = 0;
        for (auto& [k, v] : cv.by.items())
            if (k != me_id) them += v;
        Counter em_them;
        for (auto& [k, cnt] : cv.emoji)
            if (k != me_id) em_them.update(cnt);
        std::vector<double> gaps_them;
        for (auto& [k, gs] : cv.gaps)
            if (k != me_id) gaps_them.insert(gaps_them.end(), gs.begin(), gs.end());
        auto [streak, streak_end] = cv.dates.empty() ? std::pair<int, std::string>{0, ""} : longest_streak(cv.dates);
        const Json& fr = std::as_const(friends)[uid];
        double starts_them = 0;
        for (auto& [k, v] : cv.starts.items())
            if (k != me_id) starts_them += v;
        double rm = 0, rt = 0;
        bool has_rm = cv.gaps.count(me_id) && median(cv.gaps[me_id], rm);
        bool has_rt = median(gaps_them, rt);
        Json p = Json::object();
        p["id"] = uid;
        p["name"] = name;
        p["username"] = u["username"].str();
        p["avatar"] = u["avatar"].str();
        p["mine"] = static_cast<int64_t>(mine);
        p["theirs"] = static_cast<int64_t>(them);
        p["calls"] = cv.calls;
        p["call_secs"] = std::llround(cv.call_secs);
        if (cv.longest_call) {
            Json lc = Json::array();
            lc.push_back(std::llround(cv.longest_call->dur));
            lc.push_back(cv.longest_call->ts);
            p["longest_call"] = lc;
        } else {
            p["longest_call"] = Json();
        }
        p["missed_me"] = cv.missed_me;
        p["missed_them"] = cv.missed_them;
        p["active_days"] = static_cast<int64_t>(cv.dates.size());
        p["streak"] = streak;
        p["streak_end"] = streak_end;
        p["starts_me"] = static_cast<int64_t>(cv.starts.get(me_id));
        p["starts_them"] = static_cast<int64_t>(starts_them);
        p["reply_me"] = null_or(has_rm, rm);
        p["reply_them"] = null_or(has_rt, rt);
        auto mine_em = cv.emoji.count(me_id) ? cv.emoji[me_id] : Counter();
        p["emoji_me"] = top_list(mine_em, 6);
        p["emoji_them"] = top_list(em_them, 6);
        p["first"] = cv.first_t ? Json(*cv.first_t) : Json();
        p["last"] = cv.last_t ? Json(*cv.last_t) : Json();
        p["friend_since"] = fr["since"];
        p["nick"] = fr["nick"].str();
        people.push_back(std::move(p));
        for (auto& [k, v] : cv.call_with.items())
            if (!hid.count(k)) all_calls.add(k, v);
        call_months.update(cv.call_months);
        call_n += cv.calls;
        call_secs += cv.call_secs;
        missed_me += cv.missed_me;
        missed_them += cv.missed_them;
        if (cv.longest_call && (!longest || cv.longest_call->dur > longest->dur))
            longest = Convo::Call{cv.longest_call->dur, cv.longest_call->ts, {uid}};
    }
    std::stable_sort(people.arr().begin(), people.arr().end(), [](const Json& a, const Json& b) {
        return a["mine"].as_int() + a["theirs"].as_int() > b["mine"].as_int() + b["theirs"].as_int();
    });

    Json group_list = Json::array();
    for (auto* c : groups) {
        std::vector<std::string> names;
        for (auto& r : (*c)["recipients"].arr())
            if (!hid.count(id_of(r["id"]))) names.push_back(user_label(r));
        std::string name = (*c)["name"].str();
        if (name.empty()) {
            std::vector<std::string> head(names.begin(), names.begin() + std::min<size_t>(4, names.size()));
            name = join(head, ", ") + (names.size() > 4 ? " \xE2\x80\xA6" : "");
        }
        if (name.empty()) name = "Group chat";
        Convo cv(me_id);
        read(id_of((*c)["id"]), name, reader(cv, name));
        cv.finish();
        std::map<std::string, std::string> by_name;
        for (auto& r : (*c)["recipients"].arr()) by_name[id_of(r["id"])] = user_label(r);
        by_name[me_id] = "You";
        auto rn = cv.renames;
        std::stable_sort(rn.begin(), rn.end());
        Json renames = Json::array();
        size_t from = rn.size() > 30 ? rn.size() - 30 : 0;
        for (size_t i = from; i < rn.size(); ++i) {
            auto& [t, a, nm] = rn[i];
            Json e = Json::array();
            e.push_back(t);
            auto it = by_name.find(a);
            e.push_back(hid.count(a) ? std::string("Someone") : (it != by_name.end() ? it->second : "Someone"));
            e.push_back(nm);
            renames.push_back(e);
        }
        Json g = Json::object();
        g["id"] = id_of((*c)["id"]);
        g["name"] = name;
        g["count"] = static_cast<int64_t>(cv.by.get(me_id));
        g["total"] = static_cast<int64_t>(cv.by.sum());
        g["members"] = static_cast<int64_t>((*c)["recipients"].size() + 1);
        g["calls"] = cv.calls;
        g["call_secs"] = std::llround(cv.call_secs);
        g["renames"] = renames;
        g["icon"] = (*c)["icon"].str();
        group_list.push_back(std::move(g));
        for (auto& [k, v] : cv.call_with.items())
            if (!hid.count(k)) all_calls.add(k, v);
        call_months.update(cv.call_months);
        call_n += cv.calls;
        call_secs += cv.call_secs;
        if (cv.longest_call && (!longest || cv.longest_call->dur > longest->dur)) {
            std::vector<std::string> ps;
            for (auto& p : cv.longest_call->parts)
                if (!hid.count(p)) ps.push_back(p);
            longest = Convo::Call{cv.longest_call->dur, cv.longest_call->ts, ps};
        }
    }
    std::stable_sort(group_list.arr().begin(), group_list.arr().end(),
                     [](const Json& a, const Json& b) { return a["count"].as_int() > b["count"].as_int(); });

    Json servers = Json::array(), channels = Json::array();
    for (auto& g : guilds.arr()) {
        std::string gid = id_of(g["id"]), gname = g["name"].str();
        Page pg = first[gid];
        int64_t total = pg.total;
        std::vector<Json> msgs = pg.msgs;
        std::vector<std::pair<std::string, std::string>> threads = pg.threads;
        Counter counts;
        std::set<std::string> seen;
        auto take = [&](const std::vector<Json>& batch) {
            int news = 0;
            for (auto& m : batch) {
                std::string mid = id_of(m["id"]);
                if (mid.empty() || seen.count(mid)) continue;
                seen.insert(mid);
                ++news;
                if (id_of(m["author"]["id"]) != me_id) continue;
                double ts = snowflake_time(mid);
                if (ts < since) continue;
                ++msgs_;
                counts.add(id_of(m["channel_id"]));
                st.add(m, ts, gname, true);
                st.react(m);
            }
            return news;
        };
        take(msgs);
        int64_t pages = 0;
        while (!msgs.empty() && static_cast<int64_t>(seen.size()) < total && pages < total / 20 + 40) {
            uint64_t lo = UINT64_MAX;
            for (auto& m : msgs) lo = std::min(lo, to_u64(id_of(m["id"])));
            Page nx = search_page(gid, std::to_string(lo));
            msgs = nx.msgs;
            threads.insert(threads.end(), nx.threads.begin(), nx.threads.end());
            ++pages;
            progress(gname);
            if (!take(msgs)) break;
        }
        int64_t n = static_cast<int64_t>(counts.sum());
        Json entry = Json::object();
        entry["id"] = gid;
        entry["name"] = gname;
        entry["icon"] = g["icon"].str();
        entry["count"] = n;
        entry["found"] = total;
        entry["channels"] = Json::array();
        if (n) {
            std::map<std::string, std::string> names;
            Json chs = get("/guilds/" + gid + "/channels");
            for (auto& ch : chs.arr()) names[id_of(ch["id"])] = ch["name"].str();
            progress(gname);
            for (auto& [k, v] : threads)
                if (!names.count(k)) names[k] = v;
            for (auto& [cid, cnt] : counts.most_common()) {
                std::string nm = names.count(cid) ? names[cid] : "";
                Json ch = Json::object();
                ch["id"] = cid;
                ch["name"] = nm;
                ch["count"] = static_cast<int64_t>(cnt);
                if (entry["channels"].size() < 10) entry["channels"].push_back(ch);
                ch["server"] = gname;
                ch["gid"] = gid;
                channels.push_back(ch);
            }
        }
        servers.push_back(std::move(entry));
    }
    auto by_count = [](const Json& a, const Json& b) { return a["count"].as_int() > b["count"].as_int(); };
    std::stable_sort(servers.arr().begin(), servers.arr().end(), by_count);
    std::stable_sort(channels.arr().begin(), channels.arr().end(), by_count);
    name_channels(servers, channels, 30);
    const Json* top =(!servers.empty() && servers[size_t(0)]["count"].as_int()) ? &servers[size_t(0)] : nullptr;

    progress("Looking at profiles\xE2\x80\xA6", true);
    Counter vc_top;
    for (auto& [day, D] : voice_["days"].items())
        for (auto& [uid, secs] : D["w"].items()) vc_top.add(uid, secs.as_num());
    for (auto& [uid, u] : voice_["users"].items()) {
        if (hid.count(uid) || users.contains(uid)) continue;
        Json o = Json::object();
        o["name"] = u["n"].str().empty() ? std::string("?") : u["n"].str();
        o["username"] = u["u"].str();
        o["avatar"] = u["a"].str();
        users[uid] = o;
    }
    std::vector<std::string> want = {me_id};
    for (size_t i = 0; i < people.size() && i < 10; ++i) want.push_back(people[i]["id"].str());
    for (auto& [u, s] : all_calls.most_common(6)) want.push_back(u);
    for (auto& [u, s] : vc_top.most_common(6))
        if (!hid.count(u)) want.push_back(u);
    std::set<std::string> done;
    for (auto& uid : want) {
        if (done.count(uid) || uid.empty() || stop_evt_.is_set()) continue;
        done.insert(uid);
        Json prof = get("/users/" + uid + "/profile", {{"with_mutual_guilds", "false"},
                                                       {"with_mutual_friends", "false"},
                                                       {"with_mutual_friends_count", "false"}});
        progress("Looking at profiles\xE2\x80\xA6");
        if (prof["user"].truthy()) {
            const Json& up = prof["user_profile"];
            if (uid != me_id) know(prof["user"]);
            if (users.contains(uid) && uid != me_id) {
                users[uid]["name"] = user_label(prof["user"]);
                users[uid]["avatar"] = prof["user"]["avatar"].str();
            }
            if (book) book->observe(prof["user"], {{"bio", up["bio"].str()}, {"pronouns", up["pronouns"].str()}}, now);
        } else if (!users.contains(uid) && uid != me_id) {
            know(get("/users/" + uid));
        }
    }
    for (auto& [uid, info] : st.users.items())
        if (!users.contains(uid)) users[uid] = info;

    Json fun = st.result();
    int64_t s_total = 0, d_total = 0, g_total = 0, received = 0;
    for (auto& x : servers.arr()) s_total += x["count"].as_int();
    for (auto& x : people.arr()) {
        d_total += x["mine"].as_int();
        received += x["theirs"].as_int();
    }
    for (auto& x : group_list.arr()) g_total += x["count"].as_int();
    Json res = Json::object();
    res["v"] = 2;
    res["when"] = now;
    res["since"] = since;
    res["days"] = days_;
    Json user = Json::object();
    user["id"] = me_id;
    user["name"] = user_label(me);
    user["username"] = me["username"].str();
    user["avatar"] = me["avatar"].str();
    user["created"] = snowflake_time(me_id);
    user["nitro"] = me["premium_type"].truthy();
    res["user"] = user;
    res["total"] = s_total + d_total + g_total;
    res["server_total"] = s_total;
    res["dm_total"] = d_total;
    res["group_total"] = g_total;
    res["received_dm"] = received;
    res["servers"] = servers;
    res["people"] = people;
    res["groups"] = group_list;
    Json ch30 = Json::array();
    for (size_t i = 0; i < channels.size() && i < 30; ++i) ch30.push_back(channels[i]);
    res["channels"] = ch30;
    res["top_server"] = top ? (*top)["name"].str() : "";
    res["guild_count"] = static_cast<int64_t>(guilds.size());
    res["friends"] = static_cast<int64_t>(friends.size());
    std::vector<Json> fl;
    for (auto& [uid, f] : friends.items())
        if (!hid.count(uid)) fl.push_back(f);
    std::stable_sort(fl.begin(), fl.end(), [now](const Json& a, const Json& b) {
        return (a["since"].is_null() ? now : a["since"].as_num()) < (b["since"].is_null() ? now : b["since"].as_num());
    });
    res["friends_list"] = Json(Json::Array(fl.begin(), fl.end()));
    res["fun"] = fun;
    Json calls = Json::object();
    calls["n"] = call_n;
    calls["secs"] = std::llround(call_secs);
    calls["missed_me"] = missed_me;
    calls["missed_them"] = missed_them;
    Json with = Json::object();
    for (auto& [k, v] : all_calls.items()) with[k] = std::llround(v);
    calls["with"] = with;
    Json months = Json::object();
    for (auto& [k, v] : call_months.items()) months[k] = std::llround(v);
    calls["months"] = months;
    if (longest) {
        Json lc = Json::array();
        lc.push_back(std::llround(longest->dur));
        lc.push_back(longest->ts);
        Json ps = Json::array();
        for (auto& p : longest->parts) ps.push_back(p);
        lc.push_back(ps);
        calls["longest"] = lc;
    } else {
        calls["longest"] = Json();
    }
    res["calls"] = calls;
    res["users"] = users;
    res["skipped_hidden"] = skipped;
    res["messages_read"] = msgs_;
    res["scan_secs"] = std::llround(mono() - t0_);
    std::vector<std::string> vc;
    for (auto& [k, v] : vc_top.most_common(20)) vc.push_back(k);
    download_pics(res, vc);
    return res;
}

Json WrappedScan::person() {
    double now = unix_now();
    double since = now - days_ * 86400.0;
    min_id_ = snowflake_at(since);
    {
        ScanMsg m;
        m.label = "Looking them up\xE2\x80\xA6";
        sink_(m);
    }
    Json me = get("/users/@me");
    me_id_ = id_of(me["id"]);
    if (me_id_.empty()) throw AuthError("Discord didn't return your account");
    if (hidden_.count(target_) || target_ == me_id_) throw std::runtime_error("Nothing to show for that ID");
    Json prof = get("/users/" + target_ + "/profile", {{"with_mutual_guilds", "true"}});
    Json user = prof["user"];
    if (id_of(user["id"]).empty()) user = get("/users/" + target_);
    if (id_of(user["id"]).empty()) throw std::runtime_error("Discord doesn't know that ID");
    if (days_ <= 0) {
        since = snowflake_time(target_);
        days_ = std::max(1, static_cast<int>((now - since) / 86400.0) + 1);
        min_id_ = snowflake_at(since);
    }
    if (book_) book_->observe(user, {}, now);
    std::set<std::string> mutual;
    for (auto& g : prof["mutual_guilds"].arr()) mutual.insert(id_of(g["id"]));
    Json guilds = get("/users/@me/guilds", {{"limit", "200"}});
    std::vector<const Json*> gl;
    for (auto& g : guilds.arr())
        if (mutual.empty() || mutual.count(id_of(g["id"]))) gl.push_back(&g);
    Json chans = get("/users/@me/channels");
    std::string dm;
    for (auto& c : chans.arr()) {
        const Json& rec = c["recipients"];
        if (c["type"].as_int() == 1 && rec.size() == 1 && id_of(rec[size_t(0)]["id"]) == target_) dm = id_of(c["id"]);
    }
    if (dm.empty() && !hidden_.count(target_)) dm = open_dm(target_);
    req_total_ = static_cast<int64_t>(gl.size()) * 3 + 6;
    if (!dm.empty()) req_total_ += count(dm) / 100 + 1;

    MsgStats st(target_, hidden_);
    int64_t dm_theirs = 0, dm_mine = 0;
    if (!dm.empty())
        read(dm, "Your DMs", [&](const Json& m, double ts) {
            if (!is_msg_type(m["type"].as_int())) return;
            std::string a = id_of(m["author"]["id"]);
            if (a == target_) {
                ++dm_theirs;
                st.add(m, ts, "your DMs", false);
            } else if (a == me_id_) {
                ++dm_mine;
            }
        });

    Json servers = Json::array();
    int64_t in_servers = 0;
    for (auto* gp : gl) {
        const Json& g = *gp;
        std::string gid = id_of(g["id"]), gname = g["name"].str();
        Page p = search_page(gid, "");
        progress(gname);
        int64_t total = p.total;
        if (!total) continue;
        in_servers += total;
        std::set<std::string> seen;
        Counter chans_c;
        std::vector<Json> msgs = p.msgs;
        for (int pages = 0; !msgs.empty() && pages < 60; ++pages) {
            int news = 0;
            uint64_t lo = UINT64_MAX;
            for (auto& m : msgs) {
                std::string mid = id_of(m["id"]);
                lo = std::min(lo, to_u64(mid));
                if (mid.empty() || !seen.insert(mid).second) continue;
                ++news;
                if (id_of(m["author"]["id"]) != target_) continue;
                double ts = snowflake_time(mid);
                if (ts < since) continue;
                ++msgs_;
                chans_c.add(id_of(m["channel_id"]));
                st.add(m, ts, gname, true);
            }
            if (!news || static_cast<int64_t>(seen.size()) >= total) break;
            msgs = search_page(gid, std::to_string(lo)).msgs;
            progress(gname);
        }
        Json e = Json::object();
        e["id"] = gid;
        e["name"] = gname;
        e["icon"] = g["icon"].str();
        e["count"] = total;
        servers.push_back(std::move(e));
    }
    std::stable_sort(servers.arr().begin(), servers.arr().end(),
                     [](const Json& a, const Json& b) { return a["count"].as_int() > b["count"].as_int(); });

    Json res = Json::object();
    Json u = user_entry(user);
    u["id"] = target_;
    u["created"] = snowflake_time(target_);
    if (!prof["user_profile"]["bio"].str().empty()) u["bio"] = u8_head(prof["user_profile"]["bio"].str(), 300);
    res["user"] = u;
    res["days"] = static_cast<int64_t>(days_);
    res["since"] = since;
    res["when"] = now;
    res["total"] = dm_theirs + in_servers;
    res["dm_theirs"] = dm_theirs;
    res["dm_mine"] = dm_mine;
    res["mutual"] = static_cast<int64_t>(mutual.size());
    res["servers"] = servers;
    res["fun"] = st.result();
    res["users"] = st.users;
    res["people"] = Json::array();
    res["friends_list"] = Json::array();
    res["calls"] = Json::object();
    res["calls"]["with"] = Json::object();
    voice_ = Json::object();
    voice_["guilds"] = Json::object();
    download_pics(res, {});
    return res;
}

void WrappedScan::download_pics(Json& res, const std::vector<std::string>& vc_top) {
    auto folder = wrapped_img_dir();
    const std::string cdn = "https://cdn.discordapp.com";
    auto avatar_url = [&](const std::string& uid, const std::string& h) -> std::string {
        if (!h.empty()) return cdn + "/avatars/" + uid + "/" + h + ".png?size=128";
        uint64_t v = to_u64(uid);
        if (!v) return "";
        return cdn + "/embed/avatars/" + std::to_string((v >> 22) % 6) + ".png";
    };
    struct Job {
        std::function<Json*(Json&)> where;
        std::string key, name, url;
        bool ok = false;
    };
    std::vector<Job> jobs;
    std::set<std::string> have;
    auto add = [&](std::function<Json*(Json&)> where, const std::string& key, const std::string& name,
                   const std::string& url) {
        if (url.empty()) return;
        have.insert(key);
        jobs.push_back({std::move(where), key, name, url});
    };
    std::string uid0 = res["user"]["id"].str();
    add([](Json& r) { return &r["user"]; }, "u:" + uid0, "user_" + uid0 + ".png",
        avatar_url(uid0, res["user"]["avatar"].str()));
    for (size_t i = 0; i < res["people"].size() && i < 40; ++i) {
        std::string id = res["people"][i]["id"].str();
        if (have.count("u:" + id)) continue;
        add([i](Json& r) { return &r["people"][i]; }, "u:" + id, "user_" + id + ".png",
            avatar_url(id, res["people"][i]["avatar"].str()));
    }
    std::vector<std::string> extra;
    Counter cw;
    for (auto& [k, v] : res["calls"]["with"].items()) cw.add(k, v.as_num());
    for (auto& [k, v] : cw.most_common(15)) extra.push_back(k);
    extra.insert(extra.end(), vc_top.begin(), vc_top.end());
    for (const char* key : {"mentions", "replied"}) {
        auto& a = res["fun"][key];
        for (size_t i = 0; i < a.size() && i < 12; ++i) extra.push_back(a[i][size_t(0)].str());
    }
    for (size_t i = 0; i < res["friends_list"].size() && i < 40; ++i) extra.push_back(res["friends_list"][i]["id"].str());
    for (auto& uid : extra) {
        if (uid.empty() || have.count("u:" + uid)) continue;
        if (res["users"].contains(uid)) {
            add([uid](Json& r) { return &r["users"][uid]; }, "u:" + uid, "user_" + uid + ".png",
                avatar_url(uid, res["users"][uid]["avatar"].str()));
            continue;
        }
        auto& fl = res["friends_list"];
        for (size_t i = 0; i < fl.size(); ++i)
            if (fl[i]["id"].str() == uid) {
                add([i](Json& r) { return &r["friends_list"][i]; }, "u:" + uid, "user_" + uid + ".png",
                    avatar_url(uid, fl[i]["avatar"].str()));
                break;
            }
    }
    int gcount = 0;
    for (size_t i = 0; i < res["servers"].size() && gcount < 40; ++i) {
        const Json& g = res["servers"][i];
        if (!g["count"].as_int()) continue;
        ++gcount;
        std::string id = g["id"].str(), icon = g["icon"].str();
        if (!icon.empty())
            add([i](Json& r) { return &r["servers"][i]; }, "g:" + id, "guild_" + id + ".png",
                cdn + "/icons/" + id + "/" + icon + ".png?size=128");
    }
    for (auto& [gid, gl] : voice_["guilds"].items()) {
        std::string icon = gl["i"].str();
        if (!icon.empty() && !have.count("g:" + gid))
            add([](Json&) { return nullptr; }, "g:" + gid, "guild_" + gid + ".png",
                cdn + "/icons/" + gid + "/" + icon + ".png?size=128");
    }
    std::vector<std::string> emo;
    for (const char* k : {"emoji", "reacts"})
        for (auto& e : res["fun"][k].arr()) emo.push_back(e[size_t(0)].str());
    for (size_t i = 0; i < res["people"].size() && i < 10; ++i)
        for (const char* k : {"emoji_me", "emoji_them"})
            for (auto& e : res["people"][i][k].arr()) emo.push_back(e[size_t(0)].str());
    std::set<std::string> seen_e;
    for (auto& e : emo) {
        if (!seen_e.insert(e).second) continue;
        std::string id;
        if (match_custom_emoji(e, nullptr, &id) && !id.empty())
            add([](Json&) { return nullptr; }, "e:" + e, "emoji_" + id + ".png",
                cdn + "/emojis/" + id + ".png?size=128");
    }
    for (auto& st : res["fun"]["stickers"].arr()) {
        std::string id = st[size_t(2)].str();
        int64_t fmt = st[size_t(3)].as_int(1);
        if (id.empty() || fmt == 3 || have.count("s:" + id)) continue;
        add([](Json&) { return nullptr; }, "s:" + id, "sticker_" + id + ".png",
            "https://media.discordapp.net/stickers/" + id + (fmt == 4 ? ".gif" : ".png") + "?size=160");
    }
    for (auto& g : res["fun"]["gif_top"].arr()) {
        std::string key = g[size_t(0)].str(), url = g[size_t(2)].str();
        if (url.empty() || have.count("gif:" + key)) continue;
        char hx[24];
        std::snprintf(hx, sizeof hx, "%016llx", static_cast<unsigned long long>(std::hash<std::string>{}(key)));
        add([](Json&) { return nullptr; }, "gif:" + key, std::string("gif_") + hx + ".png", url);
    }
    res["emoji_img"] = Json::object();
    res["imgs"] = Json::object();
    req_total_ = req_done_ + 1;
    {
        ScanMsg m;
        m.done = req_done_;
        m.total = req_total_;
        m.label = "Downloading pictures\xE2\x80\xA6";
        m.msgs = msgs_;
        sink_(m);
    }
    std::atomic<size_t> next{0};
    std::vector<std::thread> pool;
    for (int t = 0; t < 6; ++t)
        pool.emplace_back([&] {
            for (;;) {
                size_t i = next++;
                if (i >= jobs.size() || stop_evt_.is_set()) return;
                try {
                    auto r = net::get(jobs[i].url, {{"User-Agent", BROWSER_UA}}, 10000);
                    if (r.status == 200 && !r.body.empty() && write_file(folder / jobs[i].name, r.body))
                        jobs[i].ok = true;
                } catch (...) {
                }
            }
        });
    for (auto& t : pool) t.join();
    for (auto& j : jobs) {
        if (!j.ok) continue;
        if (Json* e = j.where(res)) (*e)["img"] = j.name;
        res["imgs"][j.key] = j.name;
        if (j.key.rfind("e:", 0) == 0) res["emoji_img"][j.key.substr(2)] = j.name;
    }
}

}
