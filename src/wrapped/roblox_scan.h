#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "core/json.h"
#include "core/paths.h"
#include "core/sync.h"
#include "wrapped/scan.h"

namespace ly::roblox {

fs::path result_path();
fs::path img_dir();
Json load_result();

class RobloxScan : public std::enable_shared_from_this<RobloxScan> {
public:
    RobloxScan(std::string cookie, int days, std::function<void(wrapped::ScanMsg)> sink);
    void start();
    void stop() { stop_evt_.set(); }
    bool alive() const { return alive_.load(); }

private:
    std::string cookie_, csrf_;
    int days_;
    std::function<void(wrapped::ScanMsg)> sink_;
    Event stop_evt_;
    std::atomic<bool> alive_{false};
    int step_ = 0;

    void run();
    Json scan();
    void progress(const std::string& label);
    Json get(const std::string& url);
    Json post(const std::string& url, const Json& body);
    Json request(const std::string& method, const std::string& url, const std::string& body);
    void pages(const std::string& url, int max_pages, const std::function<bool(const Json& page)>& each);
    void pictures(Json& res);
};

}
