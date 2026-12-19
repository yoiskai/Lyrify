#include "tiktok/tiktok.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <random>

#include "core/text.h"
#include "core/timeutil.h"

namespace ly::tiktok {

namespace {

bool user_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
}

std::string segment(const std::string& s, size_t from) {
    size_t e = s.find_first_of("/?#", from);
    return s.substr(from, e == std::string::npos ? std::string::npos : e - from);
}

}

std::string clean_user(const std::string& text) {
    std::string s = lower(trim(text));
    if (!s.empty() && s[0] == '@') s.erase(0, 1);
    if (s.empty() || s.size() > 40) return "";
    for (char c : s)
        if (!user_char(c)) return "";
    return s;
}

Target parse(const std::string& text) {
    Target t;
    std::string s = trim(text);
    std::string low = lower(s);
    if (low.find("tiktok.com") == std::string::npos) {
        t.user = clean_user(s);
        if (!t.user.empty()) {
            t.kind = Target::User;
            t.url = "https://www.tiktok.com/@" + t.user;
        }
        return t;
    }
    if (low.rfind("http", 0) != 0) s = "https://" + s, low = "https://" + low;
    if (low.find("vm.tiktok.com/") != std::string::npos || low.find("vt.tiktok.com/") != std::string::npos ||
        low.find("tiktok.com/t/") != std::string::npos) {
        t.kind = Target::Short;
        t.url = s;
        return t;
    }
    size_t at = low.find("/@");
    if (at != std::string::npos) t.user = clean_user(segment(low, at + 2));
    for (const char* key : {"/video/", "/photo/"}) {
        size_t v = low.find(key);
        if (v == std::string::npos) continue;
        std::string id = segment(low, v + strlen(key));
        if (!id.empty() && std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            t.kind = Target::Video;
            t.id = id;
            t.url = "https://www.tiktok.com/@" + (t.user.empty() ? std::string("i") : t.user) + "/video/" + id;
            return t;
        }
    }
    if (!t.user.empty()) {
        t.kind = Target::User;
        t.url = "https://www.tiktok.com/@" + t.user;
    }
    return t;
}

fs::path state_path() { return data_dir() / L"tiktok.json"; }

fs::path default_folder() { return downloads_folder(L" TikTok"); }

std::string safe_name(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
            out += '_';
        else
            out += c;
    }
    out = trim(out);
    while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
    if (out.empty()) out = "tiktok";
    return u8_head(out, 80);
}

std::string ext_for(const std::string& url, const std::string& ct, const std::string& def) {
    std::string c = lower(ct);
    if (contains(c, "video/mp4")) return ".mp4";
    if (contains(c, "image/jpeg")) return ".jpg";
    if (contains(c, "image/webp")) return ".webp";
    if (contains(c, "image/png")) return ".png";
    if (contains(c, "image/heic")) return ".heic";
    if (contains(c, "audio/mpeg")) return ".mp3";
    if (contains(c, "audio/mp4")) return ".m4a";
    std::string u = lower(url.substr(0, url.find('?')));
    for (const char* e : {".jpeg", ".jpg", ".webp", ".png", ".mp4", ".mp3", ".heic"})
        if (u.size() > strlen(e) && u.compare(u.size() - strlen(e), std::string::npos, e) == 0)
            return std::string(e) == ".jpeg" ? ".jpg" : e;
    return def;
}

size_t download(const std::string& url, const std::string& cookie, const std::string& ua, fs::path& path,
                std::string& err) {
    if (url.rfind("http", 0) != 0) {
        err = "no address";
        return 0;
    }
    net::Headers h = {{"User-Agent", ua.empty() ? "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
                                                  "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36 Edg/131.0.0.0"
                                                : ua},
                      {"Referer", "https://www.tiktok.com/"},
                      {"Accept", "*/*"}};
    if (!cookie.empty()) h.push_back({"Cookie", cookie});
    try {
        auto r = net::get(url, h, 60000);
        if (!r.ok() || r.body.size() < 512) {
            err = "TikTok answered " + std::to_string(r.status);
            return 0;
        }
        if (!path.has_extension()) path += widen(ext_for(url, r.header("Content-Type"), ".bin"));
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        if (!write_atomic(path, r.body)) {
            err = "Couldn't write " + narrow(path.filename().wstring());
            return 0;
        }
        return r.body.size();
    } catch (const std::exception& e) {
        err = e.what();
        return 0;
    }
}

bool send_webhook(const std::string& url_in, const std::string& text, const std::vector<fs::path>& files,
                  std::string& err) {
    std::string url = trim(url_in);
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
        err = "The webhook URL must start with https://";
        return false;
    }
    bool discord = contains(url, "discord.com/api/webhooks") || contains(url, "discordapp.com/api/webhooks");
    net::Request req;
    req.method = "POST";
    req.url = url;
    req.timeout_ms = 60000;
    req.headers = {{"User-Agent", "Yoizentra"}};
    if (discord) {
        std::vector<fs::path> order = files;
        std::stable_sort(order.begin(), order.end(), [](const fs::path& a, const fs::path& b) {
            return (a.extension() != L".mp4") > (b.extension() != L".mp4");
        });
        constexpr size_t LIMIT = 10u * 1024 * 1024 - 64 * 1024;
        std::string boundary = "----YoizentraTikTok" + std::to_string(std::random_device{}());
        std::string body;
        std::vector<std::string> left_out;
        size_t used = 0;
        int n = 0;
        for (auto& f : order) {
            std::string data;
            if (!read_file(f, data)) continue;
            std::string name = narrow(f.filename().wstring());
            if (used + data.size() > LIMIT || n >= 10) {
                left_out.push_back(name);
                continue;
            }
            used += data.size();
            body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"files[" + std::to_string(n++) +
                    "]\"; filename=\"" + safe_name(name) + "\"\r\nContent-Type: application/octet-stream\r\n\r\n";
            body += data;
            body += "\r\n";
        }
        Json pj = Json::object();
        pj["username"] = "Yoizentra";
        std::string msg = text;
        if (!left_out.empty()) msg += "\n(too big for Discord, saved on the PC: " + join(left_out, ", ") + ")";
        pj["content"] = u8_head(msg, 1900);
        body += "--" + boundary +
                "\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n" +
                pj.dump() + "\r\n--" + boundary + "--\r\n";
        req.headers.push_back({"Content-Type", "multipart/form-data; boundary=" + boundary});
        req.body = std::move(body);
    } else {
        Json b = Json::object();
        b["text"] = text;
        b["content"] = text;
        Json names = Json::array();
        for (auto& f : files) names.push_back(narrow(f.wstring()));
        b["files"] = names;
        req.headers.push_back({"Content-Type", "application/json"});
        req.body = b.dump();
    }
    try {
        auto r = net::send(req);
        if (r.ok()) return true;
        err = "The webhook answered " + std::to_string(r.status);
        std::string b = trim(r.body);
        if (!b.empty()) err += ": " + u8_head(b, 120);
    } catch (const std::exception& e) {
        err = std::string("Couldn't reach the webhook: ") + e.what();
    }
    return false;
}

}
