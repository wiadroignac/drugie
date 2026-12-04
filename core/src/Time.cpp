#include "drugie/core/Time.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>

namespace drugie::core {

namespace {
std::tm toLocal(TimeMs t) {
    std::time_t secs = static_cast<std::time_t>(t / 1000);
    std::tm out{};
#if defined(_WIN32)
    localtime_s(&out, &secs);
#else
    localtime_r(&secs, &out);
#endif
    return out;
}
}  // namespace

TimeMs systemNowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

TimeMs startOfLocalDay(TimeMs t) {
    std::tm tm = toLocal(t);
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    return static_cast<TimeMs>(std::mktime(&tm)) * 1000;
}

std::string formatLocalDate(TimeMs t) {
    std::tm tm = toLocal(t);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return buf;
}

std::string formatLocalDateTime(TimeMs t) {
    std::tm tm = toLocal(t);
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                  tm.tm_hour, tm.tm_min);
    return buf;
}

}  // namespace drugie::core
