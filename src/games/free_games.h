#pragma once
#include <string>
#include <vector>

#include "core/json.h"
#include "core/paths.h"

namespace ly::games {

struct FreeGame {
    std::string store;
    std::string key;
    std::string title, url, image;
    std::string kind = "game";
    std::string ns, offer;
    int64_t appid = 0, subid = 0, base_appid = 0;
    double starts = 0, ends = 0;
    std::string was;
    bool upcoming = false;

    Json to_json() const;
    static FreeGame from_json(const Json& j);
};

std::string country();
std::vector<FreeGame> epic_free(const std::string& country);
std::vector<FreeGame> steam_free(const std::string& country);
std::string epic_checkout_url(const FreeGame& g);

fs::path state_path();
std::string jwt_field(const std::string& jwt, const std::string& field);

bool send_webhook(const std::string& url, const std::string& headline, const FreeGame* g, std::string& err);

}
