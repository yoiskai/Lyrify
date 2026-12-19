#include <windows.h>

#include <cstdio>
#include <string>

#include "core/json.h"
#include "core/paths.h"
#include "core/text.h"
#include "discord/api.h"
#include "discord/webhook.h"
#include "lyrics/lrc.h"
#include "lyrics/spotify_client.h"

using namespace ly;

static int g_fail = 0, g_ok = 0;

static void check(bool ok, const std::string& what) {
    if (ok) {
        ++g_ok;
    } else {
        ++g_fail;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

static Json opt_str(const std::optional<std::string>& s) { return s ? Json(*s) : Json(); }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string path = argc > 1 ? argv[1] : "tests/cases.json";
    std::string text;
    if (!read_file(widen(path), text)) {
        std::printf("can't read %s\n", path.c_str());
        return 2;
    }
    Json c = Json::parse(text);

    {
        Json j = Json::parse(R"({"a":1,"b":[true,null,2.5,"xé🎵"],"c":{"d":"e"}})");
        check(j["b"][3].as_str() == "x\xC3\xA9\xF0\x9F\x8E\xB5", "json unicode escapes");
        check(Json::parse(j.dump()) == j, "json round trip");
        check(Json::parse(j.dump(2)) == j, "json round trip (indent)");
        check(j.items()[0].first == "a" && j.items()[2].first == "c", "json key order");
    }

    for (auto& k : c["clean"].arr()) {
        std::string got = clean_line(k[0].as_str(), k[1].as_bool(), k[2].as_bool());
        check(got == k[3].as_str(), "clean_line(" + k[0].as_str() + ", " + k[1].dump() + ", " + k[2].dump() +
                                        ") = [" + got + "] expected [" + k[3].as_str() + "]");
    }
    for (auto& k : c["norm"].arr()) {
        std::string got = norm(k[0].as_str());
        check(got == k[1].as_str(), "norm(" + k[0].as_str() + ") = [" + got + "] expected [" + k[1].as_str() + "]");
    }
    for (auto& k : c["first_artist"].arr()) {
        std::string got = first_artist(k[0].as_str());
        check(got == k[1].as_str(), "first_artist(" + k[0].as_str() + ") = [" + got + "]");
    }
    {
        Lines got = parse_lrc(c["lrc_text"].as_str());
        const auto& exp = c["lrc"].arr();
        bool same = got.size() == exp.size();
        for (size_t i = 0; same && i < got.size(); ++i)
            same = got[i].ms == exp[i][0].as_int() && got[i].text == exp[i][1].as_str();
        check(same, "parse_lrc (" + std::to_string(got.size()) + " lines, expected " + std::to_string(exp.size()) + ")");
    }
    {
        Lines lines;
        for (auto& l : c["lines"].arr()) lines.push_back({static_cast<int>(l[0].as_int()), l[1].as_str()});
        for (auto& k : c["compose"].arr()) {
            auto prep = prepare_lyrics(lines, k[0].as_bool(), false);
            auto r = compose(*prep, k[3].as_num(), static_cast<int>(k[2].as_int()), k[1].as_str());
            bool ok = opt_str(r.text) == k[4] && r.next == k[5].as_str();
            check(ok, "compose(" + k.dump() + ") got [" + opt_str(r.text).dump() + ", " + r.next + "]");
        }
    }
    for (auto& k : c["totp"].arr()) {
        std::string got = spotify_totp(k[0].as_str(), k[1].as_int());
        check(got == k[2].as_str(), "totp(" + k[1].dump() + ") = " + got + " expected " + k[2].as_str());
    }

    for (const char* raw : {"ab.cd-e_f.gh", " \"ab.cd-e_f.gh\" ", "authorization: ab.cd-e_f.gh", "Authorization\nab.cd-e_f.gh",
                            "\xE2\x80\x8B" "ab.cd-e_f.gh\xC2\xA0"})
        check(clean_token(raw) == "ab.cd-e_f.gh", std::string("clean_token(") + raw + ") = " + clean_token(raw));
    check(contains(refused_text("<html>blocked</html>"), "VPN"), "refused_text: firewall page");
    check(contains(refused_text(R"({"message":"You need to verify your account","code":40002})"), "verify"), "refused_text: verify");
    check(contains(refused_text(R"({"message":"Missing Access","code":50001})"), "Missing Access"), "refused_text: message");

    {
        const std::string tok(68, 'a'), want = "https://discord.com/api/webhooks/123456789012345678/" + tok + "?wait=true";
        check(webhook_url("https://discord.com/api/webhooks/123456789012345678/" + tok) == want, "webhook_url: plain");
        check(webhook_url(" \"https://canary.discord.com/api/v10/webhooks/123456789012345678/" + tok + "\" ") == want, "webhook_url: canary, quotes");
        check(webhook_url("https://discordapp.com/api/webhooks/123456789012345678/" + tok + "?thread_id=42") == want + "&thread_id=42", "webhook_url: thread");
        for (std::string bad : {std::string(), std::string("hello"), "https://discord.com.evil.com/api/webhooks/123456789012345678/" + tok,
                                "https://evil.com/api/webhooks/123456789012345678/" + tok, std::string("https://discord.com/api/webhooks/123456789012345678/")})
            check(webhook_url(bad).empty(), "webhook_url: refuses " + bad);
        check(hook_reply(200, "{}", 1.5).kind == HookReply::Sent && hook_reply(200, "{}", 1.5).wait == 1.5, "hook_reply: sent");
        auto w = hook_reply(429, R"({"retry_after":2.5})");
        check(w.kind == HookReply::Wait && w.wait == 2.5, "hook_reply: rate limit");
        check(hook_reply(413, "").kind == HookReply::Skip, "hook_reply: too big");
        check(hook_reply(404, "").kind == HookReply::Dead && hook_reply(502, "").kind == HookReply::Retry, "hook_reply: gone, trouble");
    }

    std::printf("%d passed, %d failed\n", g_ok, g_fail);
    return g_fail ? 1 : 0;
}
