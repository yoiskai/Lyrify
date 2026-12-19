#include "core/timeutil.h"

#include <chrono>

namespace ly {

double mono() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

double unix_now() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

std::tm local_tm(double ts) {
    std::time_t t = static_cast<std::time_t>(ts < 0 ? unix_now() : ts);
    std::tm tm{};
    localtime_s(&tm, &t);
    return tm;
}

std::string local_time_str(const char* fmt, double ts) {
    std::tm tm = local_tm(ts);
    char buf[128];
    size_t n = std::strftime(buf, sizeof buf, fmt, &tm);
    return std::string(buf, n);
}

std::string utc_time_str(const char* fmt, double ts) {
    std::time_t t = static_cast<std::time_t>(ts);
    std::tm tm{};
    gmtime_s(&tm, &t);
    char buf[128];
    size_t n = std::strftime(buf, sizeof buf, fmt, &tm);
    return std::string(buf, n);
}

std::string today_ymd() { return local_time_str("%Y-%m-%d"); }

int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool parse_ymd(const std::string& s, int& y, int& m, int& d) {
    return std::sscanf(s.c_str(), "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

double parse_iso(const std::string& s) {
    int Y, M, D, h = 0, mi = 0;
    double sec = 0;
    if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%lf", &Y, &M, &D, &h, &mi, &sec) < 3) return std::nan("");
    double t = static_cast<double>(days_from_civil(Y, static_cast<unsigned>(M), static_cast<unsigned>(D))) * 86400.0 +
               h * 3600.0 + mi * 60.0 + sec;
    size_t tpos = s.find('T');
    if (tpos != std::string::npos) {
        size_t z = s.find_first_of("+-Z", tpos + 1);
        if (z != std::string::npos && s[z] != 'Z') {
            int zh = 0, zm = 0;
            if (std::sscanf(s.c_str() + z + 1, "%d:%d", &zh, &zm) >= 1) {
                double off = zh * 3600.0 + zm * 60.0;
                t -= (s[z] == '+' ? off : -off);
            }
        }
    }
    return t;
}

}
