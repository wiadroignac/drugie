#pragma once
// The lane of events left of an hour axis (the timeline and a timetable): for
// one day, groups of overlapping events stand in columns stepping left from
// the axis. An event alone in its group, tall enough and with a name that fits
// is a wide capsule labelled inside; the others are narrow capsules with a
// flag to the left: a line at the start, the time above it, the name and the
// length below (pushed down while the one above is still in the way).

#include <functional>
#include <string>
#include <vector>

#include "drugie/core/Object.hpp"
#include "drugie/ui/Renderer.hpp"

namespace drugie::app::lane {

struct Span {  // an event within one day
    core::TimeMs start = 0, end = 0;
    std::string title;
    ui::Color color{};
    core::ObjectId id;  // the app's own event (empty: the phone's, see `device`)
    int device = -1;
    bool allDay = false;
};

// The timed spans (all-day ones are skipped) of the day [day, end), sorted by
// start. `yOf` maps a time to y; `yEnd` the end of an event (it may stop short
// of the day's end). `opacity` per event; `hit` gets each event's tap area.
void drawTimed(ui::Renderer& r, const std::vector<Span>& spans, core::TimeMs day, core::TimeMs end,
               const std::function<float(core::TimeMs)>& yOf, const std::function<float(core::TimeMs)>& yEnd,
               float laneLeft, float laneRight, const std::function<float(const Span&)>& opacity,
               const std::function<void(const Span&, const ui::Rect&)>& hit);

}  // namespace drugie::app::lane
