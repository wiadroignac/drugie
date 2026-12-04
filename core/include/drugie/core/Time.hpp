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

inline constexpr TimeMs kMinuteMs = 60'000;
inline constexpr TimeMs kHourMs = 60 * kMinuteMs;
inline constexpr TimeMs kDayMs = 24 * kHourMs;

}  // namespace drugie::core
