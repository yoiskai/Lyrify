#pragma once
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "core/json.h"
#include "core/sync.h"
#include "net/websocket.h"
#include "wrapped/profile_book.h"

namespace ly::wrapped {

class VoiceTracker : public std::enable_shared_from_this<VoiceTracker> {
public:
    VoiceTracker(std::string token, std::shared_ptr<ProfileBook> book, std::set<std::string> hidden,
                 std::function<void()> on_saved);
    void start();
    void stop();
    bool alive() const { return alive_.load(); }
    const std::string& token() const { return token_; }
    Json snapshot();

    struct Status {
        std::string state;
        std::string detail;
        bool in_voice = false;
        std::string channel;
        int others = 0;
    };
    Status status();

private:
    struct VS {
        std::string c;
        bool m = false, d = false, s = false, v = false;
    };
    using Key = std::pair<std::string, std::string>;

    std::string token_;
    std::shared_ptr<ProfileBook> book_;
    std::function<void()> on_saved_;
    std::set<std::string> hidden_;
    Event stop_evt_;
    std::atomic<bool> alive_{false};
    std::mutex lock_;
    Json log_;
    std::unique_ptr<net::WebSocket> ws_;
    std::mutex ws_m_;
    std::optional<int64_t> seq_;
    std::string session_id_, resume_url_, me_;
    std::map<Key, VS> vs_;
    std::map<std::string, Json> names_;
    std::deque<std::string> names_order_;
    std::set<std::string> watch_;
    struct Cur {
        double s = 0, e = 0;
        std::string g, c;
        int p = 0;
        std::set<std::string> w;
    };
    std::optional<Cur> cur_;
    double last_;
    bool paused_ = true;
    bool dirty_ = false;
    std::string state_ = "connecting", detail_;
    bool with_presence_ = true;

    void run();
    void connect();
    void send(int op, const Json& d);
    void dispatch(const std::string& t, const Json& d);
    const std::pair<const Key, VS>* my_state() const;
    void accrue(double now);
    void session_check(double now);
    void set_voice(const std::string& gid, const Json& d, double now);
    void guild(const Json& g, double now);
    void remember(const Json& u);
    void flush();
};

}
