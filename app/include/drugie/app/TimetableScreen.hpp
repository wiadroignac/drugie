#pragma once
// A timetable (core::ObjectKind::Timetable, "rozkład zajęć"): its cycle of
// days (a week by default, Timetable::cycleDays) as an hour axis like the
// timeline's, day 1 to the last, each named by its weekday from the start day.
// Events stand left of the axis (as on the timeline, with flags), tasks right
// of it, joined to it at their hour (as on a canvas). Tapping the left side
// adds an event at that time, the right side a task; tapping one opens it.
// The "i" button opens its details (length, delete). Active timetables repeat
// on the timeline from their start day on (see core::timetableOccurrences;
// switched on in the timeline's settings).

#include <memory>
#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/ui/Scroller.hpp"

namespace drugie::app {

class CanvasScreen;

class TimetableScreen final : public Screen {
public:
    TimetableScreen(App& app, core::ObjectId id);
    ~TimetableScreen() override;

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override { scroller_.pan(e.dy); }
    void update(float dt) override { scroller_.update(dt); }
    bool isAnimating() const override { return scroller_.animating(); }

    static constexpr float kHourH = 40.f;

private:
    struct Hit {
        enum class Kind { Back, Info, Open, Lane, Free };
        Kind kind;
        ui::Rect rect;
        core::ObjectId id;
        int day = 0;     // Lane / Free: the cycle's day
        float top = 0.f; // Lane / Free: screen y of that day's 0:00
    };
    ui::Scroller scroller_;
    std::vector<Hit> hits_;
    std::unique_ptr<CanvasScreen> canvas_;  // draws the tasks as on a canvas
};

}  // namespace drugie::app
