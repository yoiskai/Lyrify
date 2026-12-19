#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "core/sync.h"
#include "media/snap.h"

namespace ly {

class Smtc {
public:
    Smtc();
    ~Smtc();
    std::optional<Snap> snapshot();
    std::string read_thumb(const Snap& snap);
    bool control(const std::string& action, double arg = 0.0);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class MediaThread {
public:
    using Done = std::function<void(const std::string& action, bool ok)>;
    explicit MediaThread(Done done);
    void send(const std::string& action, double arg = 0.0) { q_.put({action, arg}); }

private:
    struct Cmd {
        std::string action;
        double arg;
    };
    Queue<Cmd> q_;
    Done done_;
    std::thread th_;
};

}
