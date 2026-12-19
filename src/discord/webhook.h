#pragma once
#include <string>
#include <string_view>

namespace ly {

std::string webhook_url(std::string_view raw);

struct HookReply {
    enum Kind {
        Sent,
        Wait,
        Retry,
        Skip,
        Dead,
    } kind = Retry;
    double wait = 0;
    std::string text;
};

HookReply hook_reply(int status, const std::string& body, double bucket_reset = 0);
std::string hook_body(const std::string& file_name, const std::string& bytes, const std::string& text, const std::string& boundary);
HookReply hook_send(const std::string& url, const std::string& file_name, const std::string& bytes, const std::string& text);

}
