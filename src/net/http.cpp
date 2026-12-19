#include "net/http.h"

#include <windows.h>
#include <winhttp.h>

#include <mutex>

#include "core/app_info.h"
#include "core/text.h"

namespace ly::net {

namespace {

HINTERNET session() {
    static std::once_flag once;
    static HINTERNET s = nullptr;
    std::call_once(once, [] {
        s = WinHttpOpen(L"Yoizentra", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                        WINHTTP_NO_PROXY_BYPASS, 0);
        if (!s)
            s = WinHttpOpen(L"Yoizentra", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
        if (s) {
            DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
            protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
            if (!WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
                protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
                WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
            }
        }
    });
    return s;
}

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET x) : h(x) {}
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    operator HINTERNET() const { return h; }
};

std::string win_error(const char* what) {
    DWORD e = GetLastError();
    const char* name = nullptr;
    switch (e) {
        case ERROR_WINHTTP_TIMEOUT: name = "timed out"; break;
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: name = "can't resolve the server name (offline?)"; break;
        case ERROR_WINHTTP_CANNOT_CONNECT: name = "can't connect"; break;
        case ERROR_WINHTTP_CONNECTION_ERROR: name = "connection reset"; break;
        case ERROR_WINHTTP_SECURE_FAILURE: name = "TLS error"; break;
        default: break;
    }
    return std::string(what) + ": " + (name ? name : ("error " + std::to_string(e)));
}

}

std::string Response::header(std::string_view name) const {
    std::string want = lower(name) + ":";
    for (auto& line : split(raw_headers, "\r\n")) {
        if (lower(line).rfind(want, 0) == 0) return trim(line.substr(want.size()));
    }
    return {};
}

Json Response::json() const { return Json::parse(body); }

Response send(const Request& req) {
    HINTERNET s = session();
    if (!s) throw NetError("WinHTTP is not available");

    std::wstring wurl = widen(req.url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    wchar_t host[256], path[8192], extra[8192];
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) throw NetError("bad URL: " + req.url);

    Handle conn(WinHttpConnect(s, host, uc.nPort, 0));
    if (!conn) throw NetError(win_error("connect"));
    std::wstring target = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    if (target.empty()) target = L"/";
    DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    std::wstring method = widen(req.method);
    Handle r(WinHttpOpenRequest(conn, method.c_str(), target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!r) throw NetError(win_error("request"));

    int t = req.timeout_ms;
    WinHttpSetTimeouts(r, t, t, t, t);
    DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(r, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof decomp);
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof redirect);

    bool has_ua = false;
    std::wstring hdrs;
    for (auto& [k, v] : req.headers) {
        if (lower(k) == "user-agent") has_ua = true;
        hdrs += widen(k) + L": " + widen(v) + L"\r\n";
    }
    if (!has_ua) hdrs += L"User-Agent: " + widen(BROWSER_UA) + L"\r\n";
    if (!hdrs.empty())
        WinHttpAddRequestHeaders(r, hdrs.c_str(), static_cast<DWORD>(-1L),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    LPVOID body = req.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(req.body.data());
    DWORD blen = static_cast<DWORD>(req.body.size());
    if (!WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, body, blen, blen, 0))
        throw NetError(win_error("send"));
    if (!WinHttpReceiveResponse(r, nullptr)) throw NetError(win_error("receive"));

    Response out;
    DWORD code = 0, sz = sizeof code;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code,
                        &sz, WINHTTP_NO_HEADER_INDEX);
    out.status = static_cast<int>(code);

    DWORD hlen = 0;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &hlen,
                        WINHTTP_NO_HEADER_INDEX);
    if (hlen) {
        std::wstring hb(hlen / sizeof(wchar_t), L'\0');
        if (WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, hb.data(), &hlen,
                                WINHTTP_NO_HEADER_INDEX))
            out.raw_headers = narrow(std::wstring_view(hb.data(), hlen / sizeof(wchar_t)));
    }

    while (true) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(r, &avail)) throw NetError(win_error("read"));
        if (!avail) break;
        size_t old = out.body.size();
        out.body.resize(old + avail);
        DWORD got = 0;
        if (!WinHttpReadData(r, out.body.data() + old, avail, &got)) throw NetError(win_error("read"));
        out.body.resize(old + got);
        if (!got) break;
        if (out.body.size() > 64u * 1024 * 1024) throw NetError("response too large");
    }
    return out;
}

Response get(const std::string& url, const Headers& headers, int timeout_ms) {
    Request r;
    r.url = url;
    r.headers = headers;
    r.timeout_ms = timeout_ms;
    return send(r);
}

Response send_json(const std::string& method, const std::string& url, const Json& body, Headers headers,
                   int timeout_ms) {
    Request r;
    r.method = method;
    r.url = url;
    r.headers = std::move(headers);
    r.headers.emplace_back("Content-Type", "application/json");
    r.body = body.dump();
    r.timeout_ms = timeout_ms;
    return send(r);
}

std::string url_encode(std::string_view s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

std::string query(const std::vector<std::pair<std::string, std::string>>& params) {
    std::string out;
    for (auto& [k, v] : params) {
        if (!out.empty()) out.push_back('&');
        out += url_encode(k) + "=" + url_encode(v);
    }
    return out;
}

}
