#pragma once
#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>

#include "core/json.h"

namespace ly::wrapped {

class ProfileBook {
public:
    ProfileBook();
    void observe(const Json& u, const std::map<std::string, std::string>& extra = {}, double now = 0);
    void save();
    Json snapshot() const;
    void clear();
    void set_hidden(std::set<std::string> h);
    int ver() const { return ver_.load(); }
    std::string current_avatar_file(const std::string& uid) const;

private:
    mutable std::recursive_mutex lock_;
    std::set<std::string> hidden_;
    bool dirty_ = false;
    std::atomic<int> ver_{0};
    Json data_;
    std::deque<std::pair<std::string, std::string>> dl_;
    bool dl_busy_ = false;
    void download_soon();
    void download();
};

}
