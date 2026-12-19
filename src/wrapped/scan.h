#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "core/json.h"
#include "core/sync.h"
#include "wrapped/profile_book.h"

namespace ly::wrapped {

struct ScanMsg {
    enum Kind { Progress, Done, Error, Stopped } kind = Progress;
    int64_t done = 0, total = 1;
    std::string label;
    int64_t msgs = 0;
    double eta = -1;
    std::string error;
    std::shared_ptr<const Json> result;
};

class WrappedScan : public std::enable_shared_from_this<WrappedScan> {
public:
    WrappedScan(std::string token, int days, std::set<std::string> hidden, std::shared_ptr<ProfileBook> book,
                Json voice, std::function<void(ScanMsg)> sink);
    void set_target(std::string uid) { target_ = std::move(uid); }
    void start();
    void stop() { stop_evt_.set(); }
    bool alive() const { return alive_.load(); }

private:
    std::string token_;
    int days_;
    std::set<std::string> hidden_;
    std::shared_ptr<ProfileBook> book_;
    Json voice_;
    std::function<void(ScanMsg)> sink_;
    Event stop_evt_;
    std::atomic<bool> alive_{false};
    int64_t req_done_ = 0, req_total_ = 1, msgs_ = 0;
    double t0_ = 0, last_post_ = 0;
    uint64_t min_id_ = 0;
    std::string me_id_;
    std::string target_;

    void run();
    Json scan();
    Json person();
    void progress(const std::string& label, bool force = false);
    Json get(const std::string& path, const std::vector<std::pair<std::string, std::string>>& params = {},
             bool search = false);
    Json call(const std::string& method, const std::string& path, const Json& body = Json());
    std::string open_dm(const std::string& uid, Json* chan = nullptr);
    void close_opened();
    std::vector<std::string> opened_;
    int64_t count(const std::string& cid);
    struct Page {
        int64_t total = 0;
        std::vector<Json> msgs;
        std::vector<std::pair<std::string, std::string>> threads;
    };
    Page search_page(const std::string& gid, const std::string& max_id);
    void name_channels(Json& servers, Json& channels, size_t top);
    void read(const std::string& cid, const std::string& label, const std::function<void(const Json&, double)>& fn);
    void download_pics(Json& res, const std::vector<std::string>& vc_top);
};

}
