#pragma once
#include <initializer_list>
#include <mutex>
#include <string>
#include <utility>

#include "core/json.h"

namespace ly {

class Stats {
public:
    Stats();
    void add(std::initializer_list<std::pair<const char*, double>> kw);
    void bump(const char* table, const std::string& key);
    void set(const char* key, Json value);
    void max(const char* key, double value);
    Json snapshot() const;
    void save(bool force = false);
    void reset();

private:
    static Json defaults();
    mutable std::mutex m_;
    Json data_;
    bool dirty_ = false;
};

}
