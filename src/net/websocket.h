#pragma once
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace ly::net {

class WSClosed : public std::runtime_error {
public:
    WSClosed(int code, const std::string& reason)
        : std::runtime_error("connection closed (" + (code ? std::to_string(code) : std::string("None")) + ") " +
                             reason),
          code(code) {}
    int code;
};

class WebSocket {
public:
    explicit WebSocket(const std::string& url, int timeout_ms = 20000);
    ~WebSocket();
    WebSocket(const WebSocket&) = delete;
    WebSocket& operator=(const WebSocket&) = delete;

    std::optional<std::string> poll(double secs);
    void send(const std::string& text);
    void close();

private:
    struct State;
    std::shared_ptr<State> st_;
};

}
