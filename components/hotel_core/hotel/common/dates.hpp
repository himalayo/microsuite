// Dates as Arcturus shows them, from times in seconds on core::now_us()'s clock, in UTC.
#pragma once

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include "core/clock.hpp"
#include "core/config.hpp"

namespace hotel::dates {

inline std::tm utc(int64_t clock_s) {
    const std::time_t at = std::time_t(clock_s + core::unix_offset_s());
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

// "HH:mm", for chat logs (SimpleDateFormat's, in Arcturus's time zone: UTC here).
inline std::string hour_minute(int64_t clock_s) {
    const std::tm tm = utc(clock_s);
    char buf[24];
    std::snprintf(buf, sizeof buf, "%02d:%02d", tm.tm_hour, tm.tm_min);
    return buf;
}

// Java's Date.toString, "EEE MMM dd HH:mm:ss zzz yyyy", in UTC.
inline std::string java_date(int64_t clock_s) {
    static constexpr const char* DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static constexpr const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const std::tm tm = utc(clock_s);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%s %s %02d %02d:%02d:%02d UTC %04d", DAYS[tm.tm_wday % 7], MONTHS[tm.tm_mon % 12], tm.tm_mday,
                  tm.tm_hour, tm.tm_min, tm.tm_sec, tm.tm_year + 1900);
    return buf;
}

// Unix seconds, as Arcturus keeps times.
inline int64_t unix_s(int64_t clock_s) { return clock_s + core::unix_offset_s(); }

// Days since 1970-01-01 of a civil date in the proleptic Gregorian calendar, and back (Howard Hinnant's algorithms): what timegm
// and gmtime_r do for a date, without them (newlib on the board has no timegm).
inline int64_t days_from_civil(int64_t y, int64_t m, int64_t d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

struct Civil {
    int64_t year, month, day;  // month 1-12
};

inline Civil civil_from_days(int64_t z) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t d = doy - (153 * mp + 2) / 5 + 1;
    const int64_t m = mp < 10 ? mp + 3 : mp - 9;
    return {yoe + era * 400 + (m <= 2), m, d};
}

// Unix seconds moved on by an interval as Arcturus's Emulator.modifyDate reads one: "<n> <unit>" pairs, units second, minute, hour,
// day, week, month and year (a plural reads as its singular, as the regex finds it inside), added in turn as Calendar.add does, in UTC:
// a month or a year on keeps the day, or the month's last when it has fewer. Anything else in the text is passed over.
inline int64_t after_interval(int64_t unix_s, std::string_view interval) {
    static constexpr std::string_view UNITS[] = {"second", "minute", "hour", "day", "week", "month", "year"};
    static constexpr int64_t SECONDS[] = {1, 60, 3600, 86400, 7 * 86400};
    int64_t at = unix_s;
    size_t i = 0;
    while (i < interval.size()) {
        if (!std::isdigit(static_cast<unsigned char>(interval[i]))) {
            i++;
            continue;
        }
        int64_t n = 0;
        while (i < interval.size() && std::isdigit(static_cast<unsigned char>(interval[i]))) n = std::min<int64_t>(n * 10 + (interval[i++] - '0'), 1'000'000);
        if (i >= interval.size() || interval[i] != ' ') continue;
        const std::string_view rest = interval.substr(i + 1);
        for (size_t u = 0; u < std::size(UNITS); u++) {
            if (!rest.starts_with(UNITS[u])) continue;
            if (u < std::size(SECONDS)) {
                at += n * SECONDS[u];
            } else {
                const int64_t day = at >= 0 ? at / 86400 : -((-at + 86399) / 86400), in_day = at - day * 86400;
                const Civil c = civil_from_days(day);
                const int64_t months = c.year * 12 + (c.month - 1) + (u == 5 ? n : 12 * n);
                const int64_t year = months >= 0 ? months / 12 : -((-months + 11) / 12), month = months - year * 12 + 1;
                static constexpr int64_t DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
                const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
                const int64_t last = DAYS[month - 1] + (month == 2 && leap);
                at = days_from_civil(year, month, std::min(c.day, last)) * 86400 + in_day;
            }
            i += 1 + UNITS[u].size();
            break;
        }
    }
    return at;
}

}  // namespace hotel::dates
