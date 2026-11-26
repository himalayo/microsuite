// Dates as Arcturus shows them, from times in seconds on core::now_us()'s clock, in UTC.
#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>

#include "core/clock.hpp"
#include "core/config.hpp"

namespace hotel::dates {

inline std::tm utc(int64_t clock_s) {
    const int64_t now_s = core::now_us() / core::US_PER_S;
    const std::time_t at = std::time_t(clock_s + (int64_t(std::time(nullptr)) - now_s));
    std::tm tm{};
    gmtime_r(&at, &tm);
    return tm;
}

// "dd-MM-yyyy": SimpleDateFormat's, for registrations and groups' creation.
inline std::string day_month_year(int64_t clock_s) {
    const std::tm tm = utc(clock_s);
    char buf[40];  // room for any int the fields hold, which keeps -Wformat-truncation quiet
    std::snprintf(buf, sizeof buf, "%02d-%02d-%04d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900);
    return buf;
}

// "d/M/yyyy", unpadded: Calendar's fields joined, for when members joined a group.
inline std::string calendar_date(int64_t clock_s) {
    const std::tm tm = utc(clock_s);
    char buf[40];
    std::snprintf(buf, sizeof buf, "%d/%d/%d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900);
    return buf;
}

// Unix seconds, as Arcturus keeps times.
inline int64_t unix_s(int64_t clock_s) { return clock_s + (int64_t(std::time(nullptr)) - core::now_us() / core::US_PER_S); }

}  // namespace hotel::dates
