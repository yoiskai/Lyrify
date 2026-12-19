#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "core/timeutil.h"

namespace ly {

inline std::string fmt_duration(double seconds) {
    int64_t s = std::max<int64_t>(0, static_cast<int64_t>(seconds));
    int64_t d = s / 86400, h = s % 86400 / 3600, m = s % 3600 / 60, sec = s % 60;
    char b[64];
    if (d) std::snprintf(b, sizeof b, "%lldd %lldh", (long long)d, (long long)h);
    else if (h) std::snprintf(b, sizeof b, "%lldh %lldm", (long long)h, (long long)m);
    else if (m) std::snprintf(b, sizeof b, "%lldm %llds", (long long)m, (long long)sec);
    else std::snprintf(b, sizeof b, "%llds", (long long)sec);
    return b;
}

inline std::string fmt_time(double seconds) {
    int64_t s = std::max<int64_t>(0, static_cast<int64_t>(seconds));
    char b[32];
    std::snprintf(b, sizeof b, "%lld:%02lld", (long long)(s / 60), (long long)(s % 60));
    return b;
}

inline std::string commas(int64_t n) {
    std::string digits = std::to_string(n < 0 ? -n : n), out;
    int c = 0;
    for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
        if (c && c % 3 == 0) out.insert(out.begin(), ',');
        out.insert(out.begin(), *it);
        ++c;
    }
    return (n < 0 ? "-" : "") + out;
}

inline std::string commas_f(double x, int decimals) {
    double r = std::round(x * std::pow(10.0, decimals)) / std::pow(10.0, decimals);
    int64_t whole = static_cast<int64_t>(std::floor(std::fabs(r)));
    std::string s = (r < 0 ? "-" : "") + commas(whole);
    if (decimals > 0) {
        char b[32];
        std::snprintf(b, sizeof b, "%.*f", decimals, std::fabs(r) - static_cast<double>(whole));
        s += (b + 1);
    }
    return s;
}

inline std::string ago(double ts) {
    if (!(ts > 0)) return "never";
    double d = unix_now() - ts;
    if (d < 45) return "just now";
    if (d < 3600) return std::to_string(static_cast<int64_t>(d / 60)) + " min ago";
    if (d < 86400) return std::to_string(static_cast<int64_t>(d / 3600)) + " h ago";
    if (d < 86400 * 30) return std::to_string(static_cast<int64_t>(d / 86400)) + " d ago";
    return local_time_str("%d %b %Y", ts);
}

}
