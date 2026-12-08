#pragma once
// The phone's calendars (Android CalendarContract, read only), through the
// Java side (DrugieActivity.queryCalendar). Asks for READ_CALENDAR the first
// time it is used; until it is granted there are no events. Elsewhere: none.

#include "drugie/ui/DeviceCalendar.hpp"

namespace drugie::platform {

class SdlCalendar final : public ui::DeviceCalendarService {
public:
    std::vector<ui::DeviceEvent> events(std::int64_t fromMs, std::int64_t toMs) override;

private:
    bool asked_ = false;
};

}  // namespace drugie::platform
