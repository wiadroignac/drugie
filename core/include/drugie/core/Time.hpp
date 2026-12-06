#pragma once

#include <string>

#include "drugie/core/Object.hpp"

namespace drugie::core {

TimeMs systemNowMs();

// Local midnight of the day containing `t`.
TimeMs startOfLocalDay(TimeMs t);

// "2026-12-04" / "2026-12-04 09:30" in local time.
std::string formatLocalDate(TimeMs t);
std::string formatLocalDateTime(TimeMs t);

// Calendar date in local time (month 1-12).
struct LocalDate {
    int year = 1970;
    int month = 1;
    int day = 1;
    bool operator==(const LocalDate&) const = default;
};
LocalDate localDate(TimeMs t);
// Local time for the given fields; out-of-range values roll over
// (month 13 = January next year, day 0 = last day of the previous month).
TimeMs localTime(int year, int month, int day, int hour = 0, int minute = 0);
int daysInMonth(int year, int month);
// 0 = Monday ... 6 = Sunday.
int weekdayMondayFirst(int year, int month, int day);

inline constexpr TimeMs kMinuteMs = 60'000;
inline constexpr TimeMs kHourMs = 60 * kMinuteMs;
inline constexpr TimeMs kDayMs = 24 * kHourMs;

}  // namespace drugie::core
