#pragma once
// Calendars of the phone's system (Google and others the user has on the
// device), read only. The app shows their events on the hour axis of a day,
// next to its own events (core::ObjectKind::Event), and never writes to them.

#include <cstdint>
#include <string>
#include <vector>

#include "drugie/ui/Geometry.hpp"

namespace drugie::ui {

struct DeviceEvent {
    std::string title;
    std::string calendar;      // name of the calendar it comes from
    std::int64_t startMs = 0;  // Unix ms; an all-day event spans local midnights
    std::int64_t endMs = 0;
    bool allDay = false;
    Color color{};             // the calendar's colour (alpha 0: none)
};

class DeviceCalendarService {
public:
    virtual ~DeviceCalendarService() = default;
    // Events overlapping [fromMs, toMs). Empty when there is no access (yet):
    // the first call may ask the user for permission.
    virtual std::vector<DeviceEvent> events(std::int64_t fromMs, std::int64_t toMs) = 0;
};

}  // namespace drugie::ui
