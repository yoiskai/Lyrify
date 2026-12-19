#pragma once
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.h"

namespace ly::net {

using Headers = std::vector<std::pair<std::string, std::string>>;

class NetError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Response {
    int status = 0;
    std::string body;
    std::string raw_headers;
    std::string header(std::string_view name) const;
    Json json() const;
    bool ok() const { return status >= 200 && status < 300; }
};

struct Request {
    std::string method = "GET";
    std::string url;
    Headers headers;
    std::string body;
    int timeout_ms = 10000;
};

Response send(const Request& req);
Response get(const std::string& url, const Headers& headers = {}, int timeout_ms = 10000);
Response send_json(const std::string& method, const std::string& url, const Json& body, Headers headers,
                   int timeout_ms = 10000);

std::string url_encode(std::string_view s);
std::string query(const std::vector<std::pair<std::string, std::string>>& params);

}
