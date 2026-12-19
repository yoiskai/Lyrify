#include "net/websocket.h"

#include <windows.h>
#include <winhttp.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "core/app_info.h"
#include "core/sync.h"
#include "core/text.h"
#include "net/http.h"

namespace ly::net {

struct WebSocket::State {
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::string> msgs;
    bool closed = false;
    int code = 0;
    std::string reason;
    HINTERNET session = nullptr, connect = nullptr, ws = nullptr;
    std::mutex send_m;
    bool shut = false;

    ~State() {
        if (ws) WinHttpCloseHandle(ws);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }

    void finish(int c, const std::string& why) {
        {
            std::lock_guard lk(m);
            if (!closed) {
                closed = true;
                code = c;
                reason = why;
            }
        }
        cv.notify_all();
    }

    static void reader(std::shared_ptr<State> s) {
        name_thread("gateway reader");
        std::string part;
        std::vector<char> buf(1 << 16);
        for (;;) {
            DWORD got = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            DWORD err = WinHttpWebSocketReceive(s->ws, buf.data(), static_cast<DWORD>(buf.size()), &got, &type);
            if (err == ERROR_WINHTTP_TIMEOUT) continue;
            if (err != NO_ERROR) {
                s->finish(0, "connection lost");
                return;
            }
            switch (type) {
            case WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE:
            case WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE:
                part.append(buf.data(), got);
                break;
            case WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE:
            case WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE:
                part.append(buf.data(), got);
                {
                    std::lock_guard lk(s->m);
                    s->msgs.push_back(std::move(part));
                }
                part.clear();
                s->cv.notify_all();
                break;
            case WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE: {
                USHORT status = 0;
                char reason[128] = {};
                DWORD rlen = 0;
                if (WinHttpWebSocketQueryCloseStatus(s->ws, &status, reason, sizeof reason - 1, &rlen) != NO_ERROR)
                    status = 0;
                s->finish(status, std::string(reason, rlen));
                return;
            }
            default: break;
            }
        }
    }
};

WebSocket::WebSocket(const std::string& url, int timeout_ms) : st_(std::make_shared<State>()) {
    std::wstring wurl = widen(url);
    if (wurl.rfind(L"wss://", 0) == 0) wurl = L"https://" + wurl.substr(6);
    else if (wurl.rfind(L"ws://", 0) == 0) wurl = L"http://" + wurl.substr(5);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256] = {}, path[2048] = {}, extra[2048] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 2047;
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = 2047;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) throw NetError("bad gateway address");
    std::wstring full = std::wstring(path) + extra;
    if (full.empty()) full = L"/";

    auto& s = *st_;
    s.session = WinHttpOpen(L"Yoizentra", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.session)
        s.session = WinHttpOpen(L"Yoizentra", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s.session) throw NetError("WinHTTP is not available");
    WinHttpSetTimeouts(s.session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    s.connect = WinHttpConnect(s.session, host, uc.nPort, 0);
    if (!s.connect) throw NetError("can't connect to the gateway");
    bool secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    HINTERNET req = WinHttpOpenRequest(s.connect, L"GET", full.c_str(), nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0);
    if (!req) throw NetError("can't open the gateway request");
    struct ReqGuard {
        HINTERNET h;
        ~ReqGuard() {
            if (h) WinHttpCloseHandle(h);
        }
    } guard{req};
    if (!WinHttpSetOption(req, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0))
        throw NetError("WebSockets aren't supported here");
    std::wstring headers = L"Origin: https://discord.com\r\nUser-Agent: " + widen(BROWSER_UA) + L"\r\n";
    if (!WinHttpSendRequest(req, headers.c_str(), static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(req, nullptr))
        throw NetError("gateway handshake failed (error " + std::to_string(GetLastError()) + ")");
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &len, WINHTTP_NO_HEADER_INDEX);
    if (status != 101) throw NetError("gateway refused: HTTP " + std::to_string(status));
    s.ws = WinHttpWebSocketCompleteUpgrade(req, 0);
    if (!s.ws) throw NetError("gateway handshake failed");
    DWORD zero = 0;
    WinHttpSetOption(s.ws, WINHTTP_OPTION_RECEIVE_TIMEOUT, &zero, sizeof zero);
    std::thread(State::reader, st_).detach();
}

WebSocket::~WebSocket() { close(); }

std::optional<std::string> WebSocket::poll(double secs) {
    auto& s = *st_;
    std::unique_lock lk(s.m);
    s.cv.wait_for(lk, std::chrono::duration<double>(secs < 0 ? 0 : secs),
                  [&] { return !s.msgs.empty() || s.closed; });
    if (!s.msgs.empty()) {
        std::string m = std::move(s.msgs.front());
        s.msgs.pop_front();
        return m;
    }
    if (s.closed) throw WSClosed(s.code, s.reason);
    return std::nullopt;
}

void WebSocket::send(const std::string& text) {
    auto& s = *st_;
    std::lock_guard lk(s.send_m);
    if (s.shut) throw NetError("connection closed");
    DWORD err = WinHttpWebSocketSend(s.ws, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                     const_cast<char*>(text.data()), static_cast<DWORD>(text.size()));
    if (err != NO_ERROR) throw NetError("gateway send failed (" + std::to_string(err) + ")");
}

void WebSocket::close() {
    auto& s = *st_;
    {
        std::lock_guard lk(s.send_m);
        if (s.shut) return;
        s.shut = true;
    }
    if (s.ws) WinHttpWebSocketShutdown(s.ws, WINHTTP_WEB_SOCKET_SUCCESS_CLOSE_STATUS, nullptr, 0);
    s.finish(1000, "closed");
}

}
