#include "wrapped/profile_book.h"

#include <thread>

#include "core/app_info.h"
#include "core/paths.h"
#include "core/sync.h"
#include "core/timeutil.h"
#include "net/http.h"
#include "wrapped/util.h"

namespace ly::wrapped {

static const char* const FIELDS[] = {"username", "global_name", "avatar", "bio", "pronouns", "tag"};

static Json fresh() {
    Json d = Json::object();
    d["start"] = unix_now();
    d["users"] = Json::object();
    return d;
}

ProfileBook::ProfileBook() {
    std::string text;
    Json d;
    if (read_file(profiles_path(), text) && Json::try_parse(text, d) && d.is_object() && d["users"].is_object())
        data_ = std::move(d);
    else
        data_ = fresh();
}

void ProfileBook::set_hidden(std::set<std::string> h) {
    std::lock_guard lk(lock_);
    hidden_ = std::move(h);
}

void ProfileBook::observe(const Json& u, const std::map<std::string, std::string>& extra, double now) {
    if (!u.is_object()) return;
    std::string uid = id_of(u["id"]);
    if (uid.empty() || u["bot"].truthy() || u["system"].truthy()) return;
    std::vector<std::pair<std::string, std::string>> vals;
    for (const char* k : {"username", "global_name", "avatar"})
        if (u.contains(k)) vals.emplace_back(k, u[k].str());
    for (const char* key : {"primary_guild", "clan"}) {
        if (!u.contains(key)) continue;
        const Json& pg = u[key];
        bool enabled = pg["identity_enabled"].is_null() ? true : pg["identity_enabled"].truthy();
        vals.emplace_back("tag", enabled ? pg["tag"].str() : "");
        break;
    }
    for (auto& [k, v] : extra) {
        bool known = false;
        for (const char* f : FIELDS) known = known || k == f;
        if (!known) continue;
        bool replaced = false;
        for (auto& kv : vals)
            if (kv.first == k) {
                kv.second = v;
                replaced = true;
            }
        if (!replaced) vals.emplace_back(k, v);
    }
    if (vals.empty()) return;
    if (now <= 0) now = unix_now();
    {
        std::lock_guard lk(lock_);
        if (hidden_.count(uid)) return;
        Json& users = data_["users"];
        if (!users.contains(uid)) {
            Json rec = Json::object();
            rec["cur"] = Json::object();
            rec["hist"] = Json::array();
            rec["first"] = now;
            users[uid] = std::move(rec);
        }
        Json& rec = users[uid];
        Json& cur = rec["cur"];
        for (auto& [k, v] : vals) {
            const Json* have = cur.find(k);
            if (!have) {
                cur[k] = v;
                dirty_ = true;
                if (k == "avatar" && !v.empty()) dl_.emplace_back(uid, v);
            } else if (have->str() != v) {
                Json e = Json::object();
                e["t"] = now;
                e["f"] = k;
                e["o"] = have->str();
                e["n"] = v;
                Json& hist = rec["hist"];
                hist.push_back(std::move(e));
                auto& a = hist.arr();
                if (a.size() > 80) a.erase(a.begin(), a.begin() + static_cast<long>(a.size() - 80));
                cur[k] = v;
                dirty_ = true;
                ++ver_;
                if (k == "avatar" && !v.empty()) dl_.emplace_back(uid, v);
            }
        }
        rec["seen"] = now;
    }
    download_soon();
}

void ProfileBook::download_soon() {
    {
        std::lock_guard lk(lock_);
        if (dl_busy_ || dl_.empty()) return;
        dl_busy_ = true;
    }
    std::thread([this] {
        name_thread("avatars");
        download();
    }).detach();
}

void ProfileBook::download() {
    auto folder = profile_img_dir();
    for (;;) {
        std::pair<std::string, std::string> job;
        {
            std::lock_guard lk(lock_);
            if (dl_.empty()) {
                dl_busy_ = false;
                return;
            }
            job = dl_.front();
            dl_.pop_front();
        }
        auto path = folder / (job.first + "_" + job.second + ".png");
        std::error_code ec;
        if (fs::exists(path, ec)) continue;
        try {
            auto r = net::get("https://cdn.discordapp.com/avatars/" + job.first + "/" + job.second + ".png?size=128",
                              {{"User-Agent", BROWSER_UA}}, 10000);
            if (r.status == 200 && !r.body.empty()) write_file(path, r.body);
        } catch (...) {
        }
    }
}

void ProfileBook::save() {
    std::string text;
    {
        std::lock_guard lk(lock_);
        if (!dirty_) return;
        dirty_ = false;
        text = data_.dump();
    }
    write_atomic(profiles_path(), text);
}

Json ProfileBook::snapshot() const {
    std::lock_guard lk(lock_);
    return data_;
}

void ProfileBook::clear() {
    {
        std::lock_guard lk(lock_);
        data_ = fresh();
        dirty_ = true;
        ++ver_;
    }
    save();
    std::error_code ec;
    for (auto& f : fs::directory_iterator(profile_img_dir(), ec))
        if (f.path().extension() == ".png") fs::remove(f.path(), ec);
}

std::string ProfileBook::current_avatar_file(const std::string& uid) const {
    std::string h;
    {
        std::lock_guard lk(lock_);
        h = data_["users"][uid]["cur"]["avatar"].str();
    }
    if (h.empty()) return {};
    std::string name = uid + "_" + h + ".png";
    std::error_code ec;
    return fs::exists(profile_img_dir() / name, ec) ? name : std::string();
}

}
