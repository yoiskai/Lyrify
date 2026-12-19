#include "wrapped/wiper.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "core/app_info.h"
#include "core/paths.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "discord/api.h"
#include "net/http.h"
#include "wrapped/util.h"

namespace ly::wrapped {

namespace {

struct Interrupted {};

uint64_t to_u64(const std::string& s) { return s.empty() ? 0 : std::strtoull(s.c_str(), nullptr, 10); }

constexpr double MIN_GAP = 1.1;
constexpr double MAX_GAP = 8.0;
constexpr size_t KEEP_ITEMS = 2000;

fs::path history_path() { return data_dir() / L"delete_history.json"; }

bool deletable(int64_t t) { return t == 0 || t == 6 || t == 19 || t == 20 || t == 21; }

std::string describe(const Json& m) {
    std::string s = trim(m["content"].str());
    const Json& at = m["attachments"];
    if (!at.empty()) {
        std::string a = at.size() == 1 ? "[" + at[size_t(0)]["filename"].str() + "]"
                                       : "[" + std::to_string(at.size()) + " files]";
        s = s.empty() ? a : s + "  " + a;
    }
    if (s.empty() && !m["sticker_items"].empty()) s = "[sticker " + m["sticker_items"][size_t(0)]["name"].str() + "]";
    if (s.empty() && !m["embeds"].empty()) s = "[embed]";
    if (s.empty() && m["type"].as_int() == 6) s = "[pinned a message]";
    if (s.empty()) s = "[empty]";
    for (char& c : s)
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    return u8_head(s, 300);
}

}

Json load_wipe_history() {
    std::string txt;
    Json j;
    if (read_file(history_path(), txt) && Json::try_parse(txt, j) && j.is_array()) return j;
    return Json::array();
}

void save_wipe_history(const Json& runs) { write_atomic(history_path(), runs.dump()); }

MessageWiper::MessageWiper(std::string token, std::string id, std::string what, std::function<void(WipeMsg)> sink)
    : token_(trim(token)), id_(trim(id)), what_(what.empty() ? "all" : std::move(what)), sink_(std::move(sink)) {}

std::string wipe_what_label(const std::string& what) {
    if (what == "voice") return "voice messages";
    if (what == "images") return "images";
    if (what == "links") return "links";
    return "";
}

bool MessageWiper::wanted(const Json& m) const {
    if (what_ == "voice") {
        if (m["flags"].as_int() & 8192) return true;
        for (auto& a : m["attachments"].arr())
            if (a.contains("waveform")) return true;
        return false;
    }
    if (what_ == "images") {
        for (auto& a : m["attachments"].arr()) {
            std::string ct = a["content_type"].str();
            if (ct.rfind("image/", 0) == 0) return true;
            std::string fn = a["filename"].str();
            for (auto& c : fn) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            for (const char* ext : {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".heic", ".avif"}) {
                size_t n = std::strlen(ext);
                if (fn.size() >= n && fn.compare(fn.size() - n, n, ext) == 0) return true;
            }
        }
        return false;
    }
    if (what_ == "links") {
        const std::string& c = m["content"].as_str();
        return c.find("http://") != std::string::npos || c.find("https://") != std::string::npos;
    }
    return true;
}

void MessageWiper::start() {
    alive_ = true;
    auto self = shared_from_this();
    std::thread([self] {
        name_thread("delete messages");
        self->run();
        self->alive_ = false;
    }).detach();
}

MessageWiper::Reply MessageWiper::call(const std::string& method, const std::string& path, const Json& body) {
    net::Headers headers = {{"Authorization", token_}, {"User-Agent", BROWSER_UA}};
    int tries = 0;
    while (tries < 30) {
        if (stop_evt_.is_set()) throw Interrupted{};
        ++tries;
        net::Response r;
        try {
            net::Request rq;
            rq.method = method;
            rq.url = std::string(DISCORD_API) + path;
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
        if (r.status == 429 || r.status == 202) {
            double wait = 2.0;
            Json j;
            if (Json::try_parse(r.body, j) && j.is_object()) wait = j["retry_after"].as_num(2.0);
            if (r.status == 429 && method == "DELETE") {
                gap_ = std::min(MAX_GAP, gap_ * 1.5);
                calm_ = 0;
            }
            status(r.status == 429 ? "Discord asked to wait " + std::to_string(static_cast<int>(wait + 0.99)) + " s\xE2\x80\xA6"
                                   : "Discord is getting the search ready\xE2\x80\xA6");
            if (stop_evt_.wait(std::min(90.0, wait + 0.5))) throw Interrupted{};
            if (tries > 5) --tries;
            continue;
        }
        if (r.status >= 500) {
            if (stop_evt_.wait(std::min(30.0, 2.0 * tries))) throw Interrupted{};
            continue;
        }
        if (r.header("X-RateLimit-Remaining") == "0") {
            double reset = 1;
            try {
                std::string ra = r.header("X-RateLimit-Reset-After");
                if (!ra.empty()) reset = std::stod(ra);
            } catch (...) {
            }
            if (stop_evt_.wait(std::min(30.0, reset + 0.2))) throw Interrupted{};
        }
        Reply out;
        out.status = r.status;
        if (!r.body.empty()) Json::try_parse(r.body, out.body);
        return out;
    }
    throw std::runtime_error("Discord kept refusing. Try again later");
}

WipeMsg MessageWiper::base() const {
    WipeMsg m;
    m.chat = chat_;
    m.deleted = deleted_;
    m.failed = failed_;
    m.skipped = skipped_;
    m.total = total_;
    double el = t_first_ > 0 ? mono() - t_first_ : 0;
    if (deleted_ > 0 && el > 1) m.per_min = deleted_ / el * 60.0;
    if (total_ >= 0) {
        int64_t left = std::max<int64_t>(0, total_ - deleted_ - failed_ - skipped_);
        double each = deleted_ > 2 && el > 1 ? el / deleted_ : gap_ + 0.25;
        m.eta = left * each;
    }
    return m;
}

void MessageWiper::status(const std::string& label) {
    WipeMsg m = base();
    m.kind = WipeMsg::Status;
    m.label = label;
    sink_(m);
}

bool MessageWiper::resolve() {
    Json me = get("/users/@me");
    me_ = id_of(me["id"]);
    if (me_.empty()) throw AuthError("Discord didn't return your account");
    auto from_channel = [&](const Json& c) {
        cid_ = id_of(c["id"]);
        int64_t t = c["type"].as_int(-1);
        const Json& rec = c["recipients"];
        if (t == 1) {
            kind_ = "dm";
            chat_ = rec.empty() ? "a DM" : user_label(rec[size_t(0)]);
        } else if (t == 3) {
            kind_ = "group";
            chat_ = c["name"].str();
            if (chat_.empty()) {
                std::vector<std::string> names;
                for (auto& u : rec.arr()) names.push_back(user_label(u));
                chat_ = names.empty() ? "a group" : join(names, ", ");
            }
        } else {
            kind_ = "server";
            gid_ = id_of(c["guild_id"]);
            chat_ = "#" + c["name"].str("channel");
            if (!gid_.empty()) {
                std::string g = get("/guilds/" + gid_)["name"].str();
                if (!g.empty()) chat_ += "  \xC2\xB7  " + g;
            }
        }
        chat_ = u8_head(chat_, 80);
    };
    Reply ch = call("GET", "/channels/" + id_);
    if (ch.status == 200 && !id_of(ch.body["id"]).empty()) {
        from_channel(ch.body);
        return true;
    }
    Json chans = get("/users/@me/channels");
    for (auto& c : chans.arr()) {
        const Json& rec = c["recipients"];
        if (c["type"].as_int() == 1 && rec.size() == 1 && id_of(rec[size_t(0)]["id"]) == id_) {
            from_channel(c);
            return true;
        }
    }
    Json body = Json::object();
    Json rec = Json::array();
    rec.push_back(id_);
    body["recipients"] = std::move(rec);
    Reply op = call("POST", "/users/@me/channels", body);
    if (op.status == 200 && !id_of(op.body["id"]).empty()) {
        from_channel(op.body);
        opened_ = cid_;
        return true;
    }
    return false;
}

void MessageWiper::delete_one(const Json& m, bool from_search) {
    if (stop_evt_.is_set()) throw Interrupted{};
    if (id_of(m["author"]["id"]) != me_) return;
    if (!wanted(m)) {
        if (from_search && total_ > 0) --total_;
        return;
    }
    if (!deletable(m["type"].as_int())) {
        ++skipped_;
        return;
    }
    std::string mid = id_of(m["id"]);
    std::string ch = id_of(m["channel_id"]);
    if (ch.empty()) ch = cid_;
    double wait = last_del_ + gap_ - mono();
    if (wait > 0 && stop_evt_.wait(wait)) throw Interrupted{};
    if (t_first_ <= 0) t_first_ = mono();
    std::string text = describe(m);
    double ts = snowflake_time(mid);
    Reply r = call("DELETE", "/channels/" + ch + "/messages/" + mid);
    last_del_ = mono();
    WipeMsg out;
    if (r.status == 204 || r.status == 200) {
        ++deleted_;
        if (++calm_ >= 40) {
            gap_ = std::max(MIN_GAP, gap_ * 0.9);
            calm_ = 0;
        }
        out = base();
        out.kind = WipeMsg::Deleted;
    } else if (r.status == 404) {
        ++skipped_;
        return;
    } else {
        ++failed_;
        out = base();
        out.kind = WipeMsg::Failed;
        std::string why = r.body["message"].str();
        out.error = why.empty() ? "HTTP " + std::to_string(r.status) : why;
    }
    out.text = text;
    out.ts = ts;
    if (items_.size() < KEEP_ITEMS) {
        Json it = Json::object();
        it["t"] = text;
        it["ts"] = ts;
        if (out.kind == WipeMsg::Failed) it["err"] = out.error;
        items_.push_back(std::move(it));
    }
    sink_(out);
}

void MessageWiper::work() {
    status("Finding the chat\xE2\x80\xA6");
    if (!resolve()) throw std::runtime_error("No chat or person with that ID. Copy the ID again");
    status("Counting your messages\xE2\x80\xA6");

    auto search = [&](const std::string& max_id) {
        std::vector<std::pair<std::string, std::string>> p = {{"author_id", me_}};
        std::string path;
        if (kind_ == "server") {
            p.emplace_back("channel_id", cid_);
            p.emplace_back("include_nsfw", "true");
            path = "/guilds/" + gid_ + "/messages/search";
        } else {
            path = "/channels/" + cid_ + "/messages/search";
        }
        if (what_ == "voice") p.emplace_back("has", "sound");
        else if (what_ == "images") p.emplace_back("has", "image");
        else if (what_ == "links") p.emplace_back("has", "link");
        p.emplace_back("sort_by", "timestamp");
        p.emplace_back("sort_order", "desc");
        if (!max_id.empty()) p.emplace_back("max_id", max_id);
        Reply r = call("GET", path + "?" + net::query(p));
        if (stop_evt_.wait(0.5)) throw Interrupted{};
        return r;
    };

    Reply first = search("");
    bool use_search = first.status == 200 && first.body.contains("total_results");
    if (use_search) {
        total_ = first.body["total_results"].as_int();
        status(total_ == 0 ? "Nothing of yours to delete here" : "Deleting\xE2\x80\xA6");
        Reply page = std::move(first);
        std::string max_id;
        for (;;) {
            std::vector<Json> msgs;
            for (auto& group : page.body["messages"].arr()) {
                if (!group.is_array() || group.empty()) continue;
                const Json* pick = &group[size_t(0)];
                for (auto& x : group.arr())
                    if (x["hit"].truthy()) {
                        pick = &x;
                        break;
                    }
                msgs.push_back(*pick);
            }
            if (msgs.empty()) break;
            std::string oldest;
            for (auto& m : msgs) {
                std::string id = id_of(m["id"]);
                if (oldest.empty() || to_u64(id) < to_u64(oldest)) oldest = id;
                delete_one(m, true);
            }
            if (oldest.empty() || oldest == max_id) break;
            max_id = oldest;
            page = search(max_id);
            if (page.status != 200) break;
        }
    }
    std::string before;
    int pages = 0;
    if (!use_search) status("Reading the chat\xE2\x80\xA6");
    for (;;) {
        if (use_search && pages >= 3) break;
        std::string path = "/channels/" + cid_ + "/messages?limit=100";
        if (!before.empty()) path += "&before=" + before;
        Reply r = call("GET", path);
        ++pages;
        if (r.status != 200 || !r.body.is_array() || r.body.empty()) break;
        for (auto& m : r.body.arr()) delete_one(m);
        before = id_of(r.body.arr().back()["id"]);
        if (r.body.size() < 100) break;
        if (!use_search && pages % 10 == 0) status("Reading the chat\xE2\x80\xA6");
    }
}

Json MessageWiper::entry(const std::string& how, const std::string& err) const {
    Json e = Json::object();
    e["at"] = unix_now();
    e["id"] = id_;
    e["chat"] = chat_.empty() ? id_ : chat_;
    e["kind"] = kind_;
    e["what"] = what_;
    e["deleted"] = deleted_;
    e["failed"] = failed_;
    e["skipped"] = skipped_;
    e["total"] = total_;
    e["secs"] = t0_ > 0 ? mono() - t0_ : 0.0;
    e["status"] = how;
    if (!err.empty()) e["error"] = err;
    e["items"] = items_;
    return e;
}

void MessageWiper::run() {
    t0_ = mono();
    WipeMsg out;
    std::string how = "done", err;
    try {
        work();
        out.kind = WipeMsg::Done;
    } catch (const Interrupted&) {
        out.kind = WipeMsg::Stopped;
        how = "stopped";
    } catch (const AuthError&) {
        out.kind = WipeMsg::Error;
        how = "error";
        err = "Discord didn't accept your sign-in. Log in again";
    } catch (const std::exception& e) {
        out.kind = WipeMsg::Error;
        how = "error";
        err = u8_head(e.what()[0] ? e.what() : "error", 160);
    }
    if (!opened_.empty()) {
        try {
            net::Request rq;
            rq.method = "DELETE";
            rq.url = std::string(DISCORD_API) + "/channels/" + opened_ + "?silent=true";
            rq.headers = {{"Authorization", token_}, {"User-Agent", BROWSER_UA}};
            rq.timeout_ms = 15000;
            net::send(rq);
        } catch (...) {
        }
    }
    WipeMsg m = base();
    m.kind = out.kind;
    m.error = err;
    if (!chat_.empty() || deleted_ || failed_) m.run = std::make_shared<const Json>(entry(how, err));
    sink_(m);
}

}
