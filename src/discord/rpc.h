#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "core/json.h"
#include "core/sync.h"

namespace ly {

class DiscordRpc {
public:
    explicit DiscordRpc(std::string app_id);
    ~DiscordRpc();
    void set(Json activity);
    bool connected() const { return connected_.load(); }
    std::string error() const;

private:
    std::string app_id_;
    std::thread th_;
    Event stop_;
    mutable std::mutex m_;
    Json want_;
    int want_ver_ = 0;
    std::string err_;
    std::atomic<bool> connected_{false};
    void* pipe_ = nullptr;
    int nonce_ = 0;

    void run();
    bool open_pipe();
    void close_pipe();
    bool write_frame(int op, const Json& body);
    bool read_frame(int& op, Json& body, double wait_s);
    bool drain();
    bool send_activity(const Json& act);
};

}
