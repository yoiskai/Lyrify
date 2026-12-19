#pragma once
#include <string>
#include <vector>

#include "core/json.h"
#include "core/paths.h"
#include "net/http.h"

namespace ly::tiktok {

struct Target {
    enum Kind { None, User, Video, Short } kind = None;
    std::string user;
    std::string id;
    std::string url;
};
Target parse(const std::string& text);
std::string clean_user(const std::string& text);

fs::path state_path();
fs::path default_folder();
std::string safe_name(const std::string& s);
std::string ext_for(const std::string& url, const std::string& content_type, const std::string& def);

size_t download(const std::string& url, const std::string& cookie, const std::string& ua, fs::path& path,
                std::string& err);

bool send_webhook(const std::string& url, const std::string& text, const std::vector<fs::path>& files,
                  std::string& err);

}
