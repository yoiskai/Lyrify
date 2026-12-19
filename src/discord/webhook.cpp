#include "discord/webhook.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>

#include "core/json.h"
#include "core/text.h"
#include "core/timeutil.h"
#include "net/http.h"

namespace ly {

std::string webhook_url(std::string_view raw) {
    std::string s;
    for (unsigned char ch : raw)
        if (ch > 32 && ch < 127 && ch != '"' && ch != '\'' && ch != '<' && ch != '>') s.push_back(static_cast<char>(ch));
    auto eat = [&](std::string_view head) {
        if (lower(s.substr(0, head.size())) != head) return false;
        s.erase(0, head.size());
        return true;
    };
    if (!eat("https://")) eat("http://");
    if (!eat("ptb.")) eat("canary.");
    if (!eat("discord.com/api/") && !eat("discordapp.com/api/")) return {};
    if (s.size() > 2 && s[0] == 'v' && s[1] >= '0' && s[1] <= '9') {
        size_t cut = s.find('/');
        if (cut == std::string::npos) return {};
        s.erase(0, cut + 1);
    }
    if (!eat("webhooks/")) return {};
    size_t i = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
    if (i < 15 || i > 25 || i >= s.size() || s[i] != '/') return {};
    size_t j = i + 1;
    auto word = [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-'; };
    while (j < s.size() && word(s[j])) ++j;
    if (j - i - 1 < 30) return {};
    std::string rest = s.substr(j);
    if (!rest.empty() && rest[0] != '?' && rest[0] != '/') return {};
    std::string url = "https://discord.com/api/webhooks/" + s.substr(0, j) + "?wait=true";
    if (size_t t = rest.find("thread_id="); t != std::string::npos) {
        std::string id;
        for (t += 10; t < rest.size() && rest[t] >= '0' && rest[t] <= '9'; ++t) id += rest[t];
        if (!id.empty()) url += "&thread_id=" + id;
    }
    return url;
}

HookReply hook_reply(int status, const std::string& body, double bucket_reset) {
    HookReply r;
    r.wait = bucket_reset;
    if (status >= 200 && status < 300) {
        r.kind = HookReply::Sent;
        return r;
    }
    Json j;
    bool json = Json::try_parse(body, j) && j.is_object();
    if (status == 429) {
        r.kind = HookReply::Wait;
        r.wait = std::clamp(json ? j["retry_after"].as_num(5) : 30.0, 0.5, 3600.0);
    } else if (status == 413 || (json && j["code"].as_int(0) == 40005)) {
        r.kind = HookReply::Skip;
        r.text = "too big for this server";
    } else if (status == 401 || status == 404) {
        r.kind = HookReply::Dead;
        r.text = "This webhook doesn't exist any more. Make a new one and paste its link.";
    } else if (status == 403) {
        r.kind = HookReply::Dead;
        r.text = "Discord refused the connection (403). Turn off your VPN or proxy and try again.";
    } else if (status >= 500 || status == 0) {
        r.kind = HookReply::Retry;
        r.text = "no answer from Discord";
    } else {
        r.kind = HookReply::Dead;
        std::string msg = json ? j.get_str("message") : std::string();
        r.text = "Discord didn't take it: " + (msg.empty() ? "HTTP " + std::to_string(status) : u8_head(msg, 120));
    }
    return r;
}

static const char* mime_of(const std::string& name) {
    size_t dot = name.rfind('.');
    std::string e = dot == std::string::npos ? "" : lower(name.substr(dot + 1));
    if (e == "jpg" || e == "jpeg") return "image/jpeg";
    if (e == "png") return "image/png";
    if (e == "webp") return "image/webp";
    if (e == "gif") return "image/gif";
    if (e == "bmp") return "image/bmp";
    if (e == "mp4" || e == "m4v") return "video/mp4";
    if (e == "mov") return "video/quicktime";
    if (e == "webm") return "video/webm";
    return "application/octet-stream";
}

std::string hook_body(const std::string& file_name, const std::string& bytes, const std::string& text, const std::string& boundary) {
    Json p = Json::object();
    if (!text.empty()) p["content"] = text;
    Json am = Json::object();
    am["parse"] = Json::array();
    p["allowed_mentions"] = am;
    std::string b;
    b.reserve(bytes.size() + 600);
    b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n";
    b += p.dump() + "\r\n";
    b += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"files[0]\"; filename=\"" + file_name + "\"\r\nContent-Type: ";
    b += mime_of(file_name);
    b += "\r\n\r\n";
    b += bytes;
    b += "\r\n--" + boundary + "--\r\n";
    return b;
}

HookReply hook_send(const std::string& url, const std::string& file_name, const std::string& bytes, const std::string& text) {
    static std::atomic<int> n{0};
    std::string boundary = "----YoizentraFile" + std::to_string(static_cast<long long>(unix_now() * 1000)) + "x" + std::to_string(++n);
    net::Request rq;
    rq.method = "POST";
    rq.url = url;
    if (const char* base = std::getenv("YOIZENTRA_HOOK_BASE")) rq.url = base + url.substr(std::string("https://discord.com").size());
    rq.headers = {{"Content-Type", "multipart/form-data; boundary=" + boundary}};
    rq.body = hook_body(file_name, bytes, text, boundary);
    rq.timeout_ms = 60000;
    try {
        auto r = net::send(rq);
        double reset = 0;
        if (r.header("X-RateLimit-Remaining") == "0") reset = std::clamp(std::atof(r.header("X-RateLimit-Reset-After").c_str()), 0.0, 60.0);
        return hook_reply(r.status, r.body, reset);
    } catch (const net::NetError&) {
        return hook_reply(0, "");
    }
}

}
