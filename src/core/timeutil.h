#pragma once
#include <cstdint>
#include <ctime>
#include <string>

namespace ly {

double mono();
double unix_now();
std::string local_time_str(const char* fmt, double ts = -1);
std::string utc_time_str(const char* fmt, double ts);
std::string today_ymd();
std::tm local_tm(double ts);
int64_t days_from_civil(int y, unsigned m, unsigned d);
bool parse_ymd(const std::string& s, int& y, int& m, int& d);
double parse_iso(const std::string& s);

}
