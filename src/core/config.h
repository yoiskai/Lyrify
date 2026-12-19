#pragma once
#include <mutex>
#include <string>
#include <string_view>

#include "core/json.h"

namespace ly {

class Config {
public:
    static Json defaults();

    void load();
    void assign(const Json& data);
    void save() const;

    Json get(std::string_view key) const;
    std::string str(std::string_view key) const;
    bool flag(std::string_view key) const;
    double num(std::string_view key) const;
    int64_t integer(std::string_view key) const;
    void set(std::string_view key, Json v);
    Json snapshot() const;

private:
    mutable std::mutex m_;
    Json data_ = defaults();
};

}
