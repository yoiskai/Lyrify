#include "discord/rpc.h"

#include <windows.h>

#include <cstdlib>
#include <cstring>

#include "core/text.h"
#include "core/timeutil.h"

namespace ly {

namespace {
enum Op { HANDSHAKE = 0, FRAME = 1, CLOSE = 2, PING = 3, PONG = 4 };
}

DiscordRpc::DiscordRpc(std::string app_id) : app_id_(std::move(app_id)) {
    th_ = std::thread([this] {
        name_thread("discord rpc");
        run();
    });
}

DiscordRpc::~DiscordRpc() {
    stop_.set();
    if (th_.joinable()) th_.join();
}

void DiscordRpc::set(Json activity) {
    std::lock_guard lk(m_);
    if (activity == want_) return;
    want_ = std::move(activity);
    ++want_ver_;
}

std::string DiscordRpc::error() const {
    std::lock_guard lk(m_);
    return err_;
}

bool DiscordRpc::write_frame(int op, const Json& body) {
    if (!pipe_) return false;
    std::string js = body.dump();
    std::string buf(8 + js.size(), '\0');
    uint32_t hdr[2] = {static_cast<uint32_t>(op), static_cast<uint32_t>(js.size())};
    std::memcpy(buf.data(), hdr, 8);
    std::memcpy(buf.data() + 8, js.data(), js.size());
    DWORD put = 0;
    return WriteFile(static_cast<HANDLE>(pipe_), buf.data(), static_cast<DWORD>(buf.size()), &put, nullptr) &&
           put == buf.size();
}

bool DiscordRpc::read_frame(int& op, Json& body, double wait_s) {
    if (!pipe_) return false;
    HANDLE h = static_cast<HANDLE>(pipe_);
    double until = mono() + wait_s;
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr)) {
            close_pipe();
            return false;
        }
        if (avail >= 8) break;
        if (mono() >= until || stop_.wait(0.03)) return false;
    }
    uint32_t hdr[2];
    DWORD got = 0;
    if (!ReadFile(h, hdr, 8, &got, nullptr) || got != 8) {
        close_pipe();
        return false;
    }
    if (hdr[1] > (1u << 20)) {
        close_pipe();
        return false;
    }
    std::string js(hdr[1], '\0');
    size_t at = 0;
    while (at < js.size()) {
        if (!ReadFile(h, js.data() + at, static_cast<DWORD>(js.size() - at), &got, nullptr) || got == 0) {
            close_pipe();
            return false;
        }
        at += got;
    }
    op = static_cast<int>(hdr[0]);
    if (!Json::try_parse(js, body)) body = Json();
    return true;
}

bool DiscordRpc::drain() {
    for (;;) {
        if (!pipe_) return false;
        DWORD avail = 0;
        if (!PeekNamedPipe(static_cast<HANDLE>(pipe_), nullptr, 0, nullptr, &avail, nullptr)) {
            close_pipe();
            return false;
        }
        if (avail < 8) return true;
        int op = 0;
        Json body;
        if (!read_frame(op, body, 1.0)) return pipe_ != nullptr;
        if (op == PING) write_frame(PONG, body);
        if (op == CLOSE) {
            close_pipe();
            return false;
        }
    }
}

bool DiscordRpc::open_pipe() {
    std::vector<std::wstring> names;
    if (const char* p = std::getenv("YOIZENTRA_RPC_PIPE")) {
        names.push_back(L"\\\\.\\pipe\\" + widen(p));
    } else {
        for (int i = 0; i < 10; ++i) names.push_back(L"\\\\.\\pipe\\discord-ipc-" + std::to_wstring(i));
    }
    for (auto& n : names) {
        HANDLE h = CreateFileW(n.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        pipe_ = h;
        Json hs = Json::object();
        hs["v"] = static_cast<int64_t>(1);
        hs["client_id"] = app_id_;
        int op = 0;
        Json body;
        if (write_frame(HANDSHAKE, hs) && read_frame(op, body, 5.0)) {
            if (op == FRAME && body["evt"].str() == "READY") {
                connected_ = true;
                std::lock_guard lk(m_);
                err_.clear();
                return true;
            }
            if (op == CLOSE) {
                std::lock_guard lk(m_);
                err_ = body["message"].str("Discord refused the connection");
            }
        }
        close_pipe();
    }
    return false;
}

void DiscordRpc::close_pipe() {
    if (pipe_) CloseHandle(static_cast<HANDLE>(pipe_));
    pipe_ = nullptr;
    connected_ = false;
}

bool DiscordRpc::send_activity(const Json& act) {
    Json args = Json::object();
    args["pid"] = static_cast<int64_t>(GetCurrentProcessId());
    if (!act.is_null()) args["activity"] = act;
    Json f = Json::object();
    f["cmd"] = "SET_ACTIVITY";
    f["args"] = std::move(args);
    std::string nonce = "ly" + std::to_string(++nonce_);
    f["nonce"] = nonce;
    if (!write_frame(FRAME, f)) {
        close_pipe();
        return false;
    }
    double until = mono() + 3.0;
    while (mono() < until) {
        int op = 0;
        Json body;
        if (!read_frame(op, body, until - mono())) return pipe_ != nullptr;
        if (op == PING) write_frame(PONG, body);
        if (op == CLOSE) {
            close_pipe();
            return false;
        }
        if (op == FRAME && body["nonce"].str() == nonce) {
            std::lock_guard lk(m_);
            err_ = body["evt"].str() == "ERROR" ? body["data"]["message"].str("Discord didn't accept it") : "";
            return true;
        }
    }
    return true;
}

void DiscordRpc::run() {
    int sent_ver = -1;
    double last_send = -100, last_try = -100;
    while (!stop_.wait(0.25)) {
        Json want;
        int ver;
        {
            std::lock_guard lk(m_);
            want = want_;
            ver = want_ver_;
        }
        if (want.is_null()) {
            if (pipe_) close_pipe();
            sent_ver = ver;
            last_try = -100;
            continue;
        }
        if (!pipe_) {
            if (mono() - last_try < 15) continue;
            last_try = mono();
            if (!open_pipe()) continue;
            sent_ver = -1;
        }
        if (!drain()) continue;
        if (ver != sent_ver && mono() - last_send >= 4.5) {
            if (!send_activity(want)) continue;
            sent_ver = ver;
            last_send = mono();
        }
    }
    close_pipe();
}

}
