#pragma once
// The week calendar (core::ObjectKind::Week, the only one): seven day cards,
// Monday to Sunday, each listing what is on that day: the phone's calendar
// events, the day's own events and every task dated that day (wherever it
// is), all-day items first, then by the hour. Arrows step a week back or
// forward. Tapping a day opens its canvas (a Day: the hour axis, with room
// for anything beside it). The pill on the top bar switches to the start
// canvas (App::showWeek).

#include <optional>
#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/ui/Scroller.hpp"

namespace drugie::app {

class WeekScreen final : public Screen {
public:
    WeekScreen(App& app, core::ObjectId id) : Screen(app, std::move(id)) {}

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override { scroller_.update(dt); }
    bool isAnimating() const override { return scroller_.animating(); }

    // A line of a day card (also used by the tests).
    struct Line {
        core::TimeMs start = 0;
        bool allDay = false;
        std::string text;
        ui::Color color{};
        bool done = false;
        core::ObjectId id;  // a task or event (empty: the phone's calendar)
    };
    std::vector<Line> linesOf(core::TimeMs dayStart);

private:
    struct Hit {
        enum class Kind { Back, Info, Mode, Prev, Next, Today, Day };
        Kind kind;
        ui::Rect rect;
        core::TimeMs day = 0;
    };

    core::TimeMs weekStart() const;  // Monday 00:00 of the shown week

    int weekOffset_ = 0;  // weeks from the current one
    ui::Scroller scroller_;
    ui::Rect viewport_{};
    float contentTop_ = 0.f;
    std::vector<Hit> hits_;
};

}  // namespace drugie::app
