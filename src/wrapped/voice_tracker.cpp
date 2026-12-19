#include "wrapped/voice_tracker.h"

#include <charconv>
#include <cmath>
#include <optional>
#include <random>
#include <set>
#include <string_view>
#include <thread>

#include "core/app_info.h"
#include "core/paths.h"
#include "core/sync.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "net/http.h"
#include "wrapped/util.h"

namespace ly::wrapped {

static const char* GATEWAY = "wss://gateway.discord.gg/?v=9&encoding=json";

namespace {

constexpr size_t NPOS = std::string_view::npos;

struct Head {
    int64_t op = -1;
    std::optional<int64_t> s;
    std::string t;
};

size_t skip_ws(std::string_view r, size_t i) {
    while (i < r.size() && (r[i] == ' ' || r[i] == '\n' || r[i] == '\r' || r[i] == '\t')) ++i;
    return i;
}

size_t skip_string(std::string_view r, size_t i) {
    for (++i; i < r.size(); ++i) {
        if (r[i] == '\\') ++i;
        else if (r[i] == '"') return i + 1;
    }
    return NPOS;
}

size_t skip_value(std::string_view r, size_t i) {
    if (i >= r.size()) return NPOS;
    if (r[i] == '"') return skip_string(r, i);
    if (r[i] == '{' || r[i] == '[') {
        int depth = 0;
        while (i < r.size()) {
            char c = r[i];
            if (c == '"') {
                i = skip_string(r, i);
                if (i == NPOS) return NPOS;
                continue;
            }
            if (c == '{' || c == '[') ++depth;
            else if ((c == '}' || c == ']') && --depth == 0) return i + 1;
            ++i;
        }
        return NPOS;
    }
    while (i < r.size() && r[i] != ',' && r[i] != '}' && r[i] != ']') ++i;
    return i;
}

bool peek_head(std::string_view r, Head& h) {
    size_t i = skip_ws(r, 0);
    if (i >= r.size() || r[i] != '{') return false;
    ++i;
    int found = 0;
    while (found < 3) {
        i = skip_ws(r, i);
        if (i >= r.size()) return false;
        if (r[i] == '}') break;
        if (r[i] != '"') return false;
        size_t kend = skip_string(r, i);
        if (kend == NPOS) return false;
        std::string_view key = r.substr(i + 1, kend - i - 2);
        i = skip_ws(r, kend);
        if (i >= r.size() || r[i] != ':') return false;
        i = skip_ws(r, i + 1);
        size_t vend = skip_value(r, i);
        if (vend == NPOS) return false;
        std::string_view val = r.substr(i, vend - i);
        while (!val.empty() && (val.back() == ' ' || val.back() == '\n' || val.back() == '\r' || val.back() == '\t'))
            val.remove_suffix(1);
        if (key == "t") {
            ++found;
            if (val.size() >= 2 && val.front() == '"') h.t = std::string(val.substr(1, val.size() - 2));
        } else if (key == "op" || key == "s") {
            ++found;
            int64_t x = 0;
            auto res = std::from_chars(val.data(), val.data() + val.size(), x);
            if (res.ec == std::errc() && res.ptr == val.data() + val.size()) {
                if (key == "op") h.op = x;
                else h.s = x;
            }
        }
        i = skip_ws(r, vend);
        if (i < r.size() && r[i] == ',') ++i;
    }
    return true;
}

bool wanted(const std::string& t) {
    static const std::set<std::string> events = {
        "READY",           "READY_SUPPLEMENTAL",  "RESUMED",          "GUILD_CREATE",
        "GUILD_DELETE",    "VOICE_STATE_UPDATE",  "USER_UPDATE",      "PRESENCE_UPDATE",
        "GUILD_MEMBER_UPDATE", "RELATIONSHIP_ADD", "RELATIONSHIP_UPDATE", "CHANNEL_CREATE"};
    return events.count(t) != 0;
}

}

VoiceTracker::VoiceTracker(std::string token, std::shared_ptr<ProfileBook> book, std::set<std::string> hidden,
                           std::function<void()> on_saved)
    : token_(trim(token)), book_(std::move(book)), on_saved_(std::move(on_saved)), hidden_(std::move(hidden)),
      log_(load_voice()), last_(unix_now()) {}

void VoiceTracker::start() {
    alive_ = true;
    auto self = shared_from_this();
    std::thread([self] {
        name_thread("voice tracker");
        try {
            self->run();
        } catch (...) {
        }
        self->alive_ = false;
    }).detach();
}

void VoiceTracker::stop() {
    stop_evt_.set();
    std::lock_guard lk(ws_m_);
    if (ws_) ws_->close();
}

const std::pair<const VoiceTracker::Key, VoiceTracker::VS>* VoiceTracker::my_state() const {
    if (me_.empty()) return nullptr;
    for (auto& kv : vs_)
        if (kv.first.second == me_ && !kv.second.c.empty()) return &kv;
    return nullptr;
}

static void add_num(Json& o, const std::string& k, double v) { o[k] = o[k].as_num() + v; }

void VoiceTracker::accrue(double now) {
    double dt = now - last_;
    last_ = now;
    if (paused_ || dt <= 0 || dt > 120 || me_.empty()) return;
    auto* mine = my_state();
    if (!mine) return;
    const std::string gid = mine->first.first;
    const VS st = mine->second;
    std::vector<std::string> others;
    for (auto& [k, s] : vs_)
        if (k.first == gid && s.c == st.c && k.second != me_) others.push_back(k.second);
    if (log_["start"].is_null()) log_["start"] = now - dt;
    std::string dk = day_key(now - dt / 2);
    Json& days = log_["days"];
    if (!days.contains(dk)) {
        Json D = Json::object();
        for (const char* k : {"t", "alone", "m", "d", "s", "v"}) D[k] = 0.0;
        D["g"] = Json::object();
        D["c"] = Json::object();
        D["w"] = Json::object();
        days[dk] = std::move(D);
    }
    Json& D = days[dk];
    add_num(D, "t", dt);
    add_num(D["g"], gid, dt);
    add_num(D["c"], st.c, dt);
    if (others.empty()) add_num(D, "alone", dt);
    if (st.m) add_num(D, "m", dt);
    if (st.d) add_num(D, "d", dt);
    if (st.s) add_num(D, "s", dt);
    if (st.v) add_num(D, "v", dt);
    int visible = 0;
    for (auto& u : others) {
        if (hidden_.count(u)) continue;
        ++visible;
        add_num(D["w"], u, dt);
        auto nm = names_.find(u);
        if (!log_["users"].contains(u) && nm != names_.end()) log_["users"][u] = nm->second;
    }
    if (cur_) {
        cur_->e = now;
        cur_->p = std::max(cur_->p, visible);
        for (auto& u : others)
            if (!hidden_.count(u)) cur_->w.insert(u);
    }
    dirty_ = true;
}

void VoiceTracker::session_check(double now) {
    auto* mine = my_state();
    std::optional<std::pair<std::string, std::string>> key;
    if (mine) key = std::make_pair(mine->first.first, mine->second.c);
    if (cur_ && (!key || std::make_pair(cur_->g, cur_->c) != *key)) {
        if (cur_->e - cur_->s >= 30) {
            Json s = Json::object();
            s["s"] = std::llround(cur_->s);
            s["e"] = std::llround(cur_->e);
            s["g"] = cur_->g;
            s["c"] = cur_->c;
            s["p"] = cur_->p;
            Json w = Json::array();
            int n = 0;
            for (auto& u : cur_->w)
                if (n++ < 25) w.push_back(u);
            s["w"] = std::move(w);
            auto& a = log_["sessions"].arr();
            a.push_back(std::move(s));
            if (a.size() > 3000) a.erase(a.begin(), a.begin() + static_cast<long>(a.size() - 3000));
        }
        cur_.reset();
        dirty_ = true;
    }
    if (key && !cur_) {
        Cur c;
        c.s = c.e = now;
        c.g = key->first;
        c.c = key->second;
        cur_ = c;
    }
}

void VoiceTracker::remember(const Json& u) {
    std::string id = id_of(u["id"]);
    if (id.empty()) return;
    Json n = Json::object();
    n["n"] = user_label(u);
    n["u"] = u["username"].str();
    n["a"] = u["avatar"].str();
    if (!names_.count(id)) names_order_.push_back(id);
    names_[id] = std::move(n);
    while (names_.size() > 5000 && !names_order_.empty()) {
        names_.erase(names_order_.front());
        names_order_.pop_front();
    }
}

void VoiceTracker::set_voice(const std::string& gid, const Json& d, double now) {
    std::string uid = id_of(d["user_id"]);
    if (uid.empty()) uid = id_of(d["member"]["user"]["id"]);
    if (uid.empty() || gid.empty()) return;
    const Json& u = d["member"]["user"];
    if (u.is_object() && !u.empty()) remember(u);
    std::string cid = id_of(d["channel_id"]);
    if (!cid.empty()) {
        VS s;
        s.c = cid;
        s.m = d["self_mute"].truthy() || d["mute"].truthy();
        s.d = d["self_deaf"].truthy() || d["deaf"].truthy();
        s.s = d["self_stream"].truthy();
        s.v = d["self_video"].truthy();
        vs_[{gid, uid}] = s;
    } else {
        vs_.erase({gid, uid});
    }
    if (uid == me_) session_check(now);
}

void VoiceTracker::guild(const Json& g, double now) {
    std::string gid = id_of(g["id"]);
    if (gid.empty()) return;
    const Json& props = g["properties"];
    std::string name = g["name"].str();
    if (name.empty()) name = props["name"].str();
    if (!name.empty()) {
        Json o = Json::object();
        o["n"] = name;
        std::string icon = g["icon"].str();
        o["i"] = icon.empty() ? props["icon"].str() : icon;
        log_["guilds"][gid] = std::move(o);
    }
    for (auto& c : g["channels"].arr()) {
        int64_t t = c["type"].as_int(-1);
        std::string cid = id_of(c["id"]);
        if ((t == 2 || t == 13) && !cid.empty()) {
            Json o = Json::object();
            o["n"] = c["name"].str();
            o["g"] = gid;
            log_["chans"][cid] = std::move(o);
        }
    }
    if (!log_["tchans"].is_object()) log_["tchans"] = Json::object();
    for (const char* list : {"channels", "threads"})
        for (auto& c : g[list].arr()) {
            int64_t t = c["type"].as_int(-1);
            std::string cid = id_of(c["id"]), nm = c["name"].str();
            if (cid.empty() || nm.empty() || t == 2 || t == 13 || t == 4) continue;
            log_["tchans"][cid] = nm;
        }
    for (auto& m : g["members"].arr()) remember(m["user"]);
    for (auto& v : g["voice_states"].arr()) set_voice(gid, v, now);
}

void VoiceTracker::flush() {
    std::string text;
    {
        std::lock_guard lk(lock_);
        if (!dirty_) return;
        dirty_ = false;
        for (auto& [day, D] : log_["days"].items())
            for (const char* k : {"t", "alone", "m", "d", "s", "v"}) D[k] = std::round(D[k].as_num() * 10) / 10;
        text = log_.dump();
    }
    write_atomic(voice_path(), text);
    book_->save();
    if (on_saved_) on_saved_();
}

Json VoiceTracker::snapshot() {
    std::lock_guard lk(lock_);
    accrue(unix_now());
    Json snap = log_;
    snap["now"] = Json();
    if (auto* mine = my_state()) {
        Json now = Json::object();
        now["g"] = mine->first.first;
        now["c"] = mine->second.c;
        now["since"] = cur_ ? cur_->s : unix_now();
        Json with = Json::array();
        for (auto& [k, s] : vs_)
            if (k.first == mine->first.first && s.c == mine->second.c && k.second != me_ && !hidden_.count(k.second))
                with.push_back(k.second);
        now["with"] = std::move(with);
        snap["now"] = std::move(now);
    }
    return snap;
}

VoiceTracker::Status VoiceTracker::status() {
    std::lock_guard lk(lock_);
    Status st;
    st.state = state_;
    st.detail = detail_;
    if (auto* mine = my_state()) {
        st.in_voice = true;
        st.channel = log_["chans"][mine->second.c]["n"].str();
        if (st.channel.empty()) st.channel = "voice";
        for (auto& [k, s] : vs_)
            if (k.first == mine->first.first && s.c == mine->second.c && k.second != me_) ++st.others;
    }
    return st;
}

void VoiceTracker::run() {
    double delay = 3.0;
    while (!stop_evt_.is_set()) {
        bool auth_failed = false;
        try {
            connect();
            delay = 3.0;
        } catch (const AuthError& e) {
            std::lock_guard lk(lock_);
            state_ = "error";
            detail_ = e.what();
            auth_failed = true;
        } catch (const std::exception& e) {
            if (!stop_evt_.is_set()) {
                std::lock_guard lk(lock_);
                state_ = "retry";
                detail_ = u8_head(e.what(), 140);
            }
        }
        {
            std::lock_guard lk(lock_);
            accrue(unix_now());
            paused_ = true;
        }
        {
            std::lock_guard lk(ws_m_);
            if (ws_) ws_->close();
            ws_.reset();
        }
        if (auth_failed || stop_evt_.is_set()) break;
        flush();
        if (stop_evt_.wait(delay)) break;
        delay = std::min(300.0, delay * 2);
    }
    {
        std::lock_guard lk(lock_);
        accrue(unix_now());
        paused_ = true;
        for (auto it = vs_.begin(); it != vs_.end();) it = it->first.second == me_ ? vs_.erase(it) : std::next(it);
        session_check(unix_now());
        dirty_ = true;
    }
    flush();
    std::lock_guard lk(lock_);
    if (state_ != "error") state_ = "off";
}

void VoiceTracker::send(int op, const Json& d) {
    Json p = Json::object();
    p["op"] = op;
    p["d"] = d;
    std::lock_guard lk(ws_m_);
    if (ws_) ws_->send(p.dump());
}

void VoiceTracker::connect() {
    bool resume = !session_id_.empty() && seq_.has_value();
    std::string url = (resume && !resume_url_.empty())
                          ? trim_chars(resume_url_, U"/") + "/?v=9&encoding=json"
                          : std::string(GATEWAY);
    {
        std::lock_guard lk(lock_);
        state_ = "connecting";
    }
    {
        auto ws = std::make_unique<net::WebSocket>(url);
        std::lock_guard lk(ws_m_);
        ws_ = std::move(ws);
    }
    if (stop_evt_.is_set()) throw std::runtime_error("stopped");
    auto hello_raw = ws_->poll(20);
    Json hello;
    if (!hello_raw || !Json::try_parse(*hello_raw, hello) || hello["op"].as_int(-1) != 10)
        throw std::runtime_error("no hello from the gateway");
    double interval = std::max(5.0, hello["d"]["heartbeat_interval"].as_num(41250) / 1000.0);
    if (resume) {
        Json d = Json::object();
        d["token"] = token_;
        d["session_id"] = session_id_;
        d["seq"] = *seq_;
        send(6, d);
    } else {
        Json props = Json::object();
        props["os"] = "Windows";
        props["browser"] = "Discord Client";
        props["device"] = "";
        props["system_locale"] = "en-US";
        props["browser_user_agent"] =
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) discord/1.0.9180 "
            "Chrome/128.0.6613.186 Electron/32.2.7 Safari/537.36";
        props["browser_version"] = "32.2.7";
        props["client_version"] = "1.0.9180";
        props["os_version"] = "10.0.19045";
        props["os_arch"] = "x64";
        props["app_arch"] = "x64";
        props["release_channel"] = "stable";
        Json d = Json::object();
        d["token"] = token_;
        d["capabilities"] = 0;
        d["compress"] = false;
        d["properties"] = props;
        if (with_presence_) {
            Json pr = Json::object();
            pr["status"] = "unknown";
            pr["since"] = 0;
            pr["activities"] = Json::array();
            pr["afk"] = true;
            d["presence"] = pr;
        }
        send(2, d);
    }
    std::mt19937 rng(std::random_device{}());
    std::uniform_real_distribution<double> uni(0.0, 1.0);
    double next_beat = mono() + interval * uni(rng);
    double last_ack = mono();
    double next_flush = mono() + 60;
    auto seq_json = [&] { return seq_ ? Json(*seq_) : Json(); };
    double last_accrue = 0.0;
    while (!stop_evt_.is_set()) {
        std::optional<std::string> raw;
        try {
            raw = ws_->poll(std::min(5.0, std::max(0.05, next_beat - mono())));
        } catch (const net::WSClosed& e) {
            if (e.code == 4004) throw AuthError("Discord rejected the token");
            if ((e.code == 4001 || e.code == 4002) && with_presence_ && !resume)
                with_presence_ = false;
            if (e.code == 4007 || e.code == 4009 || e.code >= 4010) {
                session_id_.clear();
                seq_.reset();
            }
            throw;
        }
        double now_m = mono();
        Head head;
        bool known = raw && peek_head(*raw, head);
        if (known && head.s) seq_ = *head.s;
        if (known && head.op == 0 && !wanted(head.t)) raw.reset();
        if (raw) {
            Json p;
            if (Json::try_parse(*raw, p)) {
                if (p["s"].is_int()) seq_ = p["s"].as_int();
                int64_t op = p["op"].as_int(-1);
                if (op == 0) {
                    dispatch(p["t"].str(), p["d"]);
                } else if (op == 11) {
                    last_ack = now_m;
                } else if (op == 1) {
                    send(1, seq_json());
                } else if (op == 7) {
                    throw std::runtime_error("Discord asked to reconnect");
                } else if (op == 9) {
                    if (!p["d"].truthy()) {
                        session_id_.clear();
                        seq_.reset();
                    }
                    stop_evt_.wait(2 + 3 * uni(rng));
                    throw std::runtime_error("session expired");
                }
            }
        }
        if (now_m >= next_beat) {
            if (now_m - last_ack > interval * 2 + 10) throw std::runtime_error("the gateway stopped answering");
            send(1, seq_json());
            next_beat = now_m + interval;
        }
        if (now_m - last_accrue >= 1.0) {
            last_accrue = now_m;
            std::lock_guard lk(lock_);
            accrue(unix_now());
        }
        if (now_m >= next_flush) {
            next_flush = now_m + 60;
            flush();
        }
    }
}

void VoiceTracker::dispatch(const std::string& t, const Json& d) {
    double now = unix_now();
    std::vector<Json> watch;
    {
        std::lock_guard lk(lock_);
        accrue(now);
        if (t == "READY") {
            me_ = id_of(d["user"]["id"]);
            session_id_ = d["session_id"].str();
            resume_url_ = d["resume_gateway_url"].str();
            vs_.clear();
            cur_.reset();
            std::map<std::string, const Json*> users;
            for (auto& u : d["users"].arr())
                if (u.is_object()) users[id_of(u["id"])] = &u;
            for (auto& g : d["guilds"].arr())
                if (g.is_object()) guild(g, now);
            for (auto& r : d["relationships"].arr()) {
                if (r["type"].as_int() != 1) continue;
                if (r["user"].is_object()) watch.push_back(r["user"]);
                else {
                    std::string id = id_of(r["user_id"]);
                    if (id.empty()) id = id_of(r["id"]);
                    auto it = users.find(id);
                    if (it != users.end()) watch.push_back(*it->second);
                }
            }
            for (auto& c : d["private_channels"].arr()) {
                if (c["type"].as_int() != 1) continue;
                if (c["recipients"].is_array() && !c["recipients"].empty()) {
                    for (auto& u : c["recipients"].arr()) watch.push_back(u);
                } else {
                    for (auto& i : c["recipient_ids"].arr()) {
                        auto it = users.find(id_of(i));
                        if (it != users.end()) watch.push_back(*it->second);
                    }
                }
            }
            watch_.clear();
            for (auto& u : watch)
                if (u.is_object() && !id_of(u["id"]).empty()) watch_.insert(id_of(u["id"]));
            paused_ = false;
            state_ = "live";
            detail_.clear();
        } else if (t == "READY_SUPPLEMENTAL") {
            for (auto& g : d["guilds"].arr())
                if (g.is_object())
                    for (auto& v : g["voice_states"].arr()) set_voice(id_of(g["id"]), v, now);
        } else if (t == "RESUMED") {
            paused_ = false;
            state_ = "live";
            detail_.clear();
        } else if (t == "GUILD_CREATE") {
            guild(d, now);
        } else if (t == "VOICE_STATE_UPDATE") {
            set_voice(id_of(d["guild_id"]), d, now);
        } else if (t == "GUILD_DELETE" && !d["unavailable"].truthy()) {
            std::string gid = id_of(d["id"]);
            for (auto it = vs_.begin(); it != vs_.end();) it = it->first.first == gid ? vs_.erase(it) : std::next(it);
            session_check(now);
        }
    }
    if (t == "READY") {
        book_->observe(d["user"], {}, now);
        for (auto& u : watch) book_->observe(u, {}, now);
    } else if (t == "USER_UPDATE") {
        book_->observe(d, {}, now);
    } else if (t == "PRESENCE_UPDATE" || t == "GUILD_MEMBER_UPDATE") {
        const Json& u = d["user"];
        bool watched;
        {
            std::lock_guard lk(lock_);
            watched = watch_.count(id_of(u["id"])) != 0;
        }
        if (watched && u.size() > 1) book_->observe(u, {}, now);
    } else if (t == "RELATIONSHIP_ADD" || t == "RELATIONSHIP_UPDATE") {
        const Json& u = d["user"];
        if (u.is_object() && d["type"].as_int() == 1) {
            {
                std::lock_guard lk(lock_);
                watch_.insert(id_of(u["id"]));
            }
            book_->observe(u, {}, now);
        }
    } else if (t == "CHANNEL_CREATE" && d["type"].as_int() == 1) {
        for (auto& u : d["recipients"].arr()) {
            {
                std::lock_guard lk(lock_);
                watch_.insert(id_of(u["id"]));
            }
            book_->observe(u, {}, now);
        }
    }
}

}
