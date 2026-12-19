#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "core/json.h"
#include "core/sync.h"

namespace ly::wrapped {

struct WipeMsg {
    enum Kind { Status, Deleted, Failed, Done, Error, Stopped } kind = Status;
    std::string label;
    std::string chat;
    std::string text;
    double ts = 0;
    int64_t deleted = 0, failed = 0, skipped = 0, total = -1;
    double eta = -1, per_min = 0;
    std::string error;
    std::shared_ptr<const Json> run;
};

class MessageWiper : public std::enable_shared_from_this<MessageWiper> {
public:
    MessageWiper(std::string token, std::string id, std::string what, std::function<void(WipeMsg)> sink);
    void start();
    void stop() { stop_evt_.set(); }
    bool alive() const { return alive_.load(); }

private:
    std::string token_, id_, what_;
    std::function<void(WipeMsg)> sink_;
    Event stop_evt_;
    std::atomic<bool> alive_{false};
    double gap_ = 1.1;
    int calm_ = 0;
    std::string me_, chat_, kind_, cid_, gid_, opened_;
    int64_t deleted_ = 0, failed_ = 0, skipped_ = 0, total_ = -1;
    double t0_ = 0, t_first_ = 0, last_del_ = 0;
    Json items_ = Json::array();

    void run();
    void work();
    struct Reply {
        int status = 0;
        Json body;
    };
    Reply call(const std::string& method, const std::string& path, const Json& body = Json());
    Json get(const std::string& path) { return call("GET", path).body; }
    bool resolve();
    bool wanted(const Json& m) const;
    void delete_one(const Json& m, bool from_search = false);
    void status(const std::string& label);
    WipeMsg base() const;
    Json entry(const std::string& how, const std::string& err) const;
};

std::string wipe_what_label(const std::string& what);

Json load_wipe_history();
void save_wipe_history(const Json& runs);

}
