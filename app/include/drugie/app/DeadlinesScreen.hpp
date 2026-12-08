#pragma once
// "Terminy": every deadline of the document chronologically (core::deadlines):
// overdue tasks first, in red, then by day ("Dziś", "Jutro", the date), each
// row with its time. Reached from the timeline by pulling it further left than
// the axis and its events (App::openDeadlines); Back returns there. Tapping a
// row opens the task or event, its checkbox ticks a task off.

#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/ui/Scroller.hpp"

namespace drugie::app {

class DeadlinesScreen final : public Screen {
public:
    // `id`: the timeline (the screen belongs to it).
    DeadlinesScreen(App& app, core::ObjectId id) : Screen(app, std::move(id)) {}

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override { scroller_.pan(e.dy); }
    void update(float dt) override { scroller_.update(dt); }
    bool isAnimating() const override { return scroller_.animating(); }

private:
    struct Hit {
        enum class Kind { Back, Open, Done };
        Kind kind;
        ui::Rect rect;
        core::ObjectId id;
    };
    ui::Scroller scroller_;
    std::vector<Hit> hits_;
};

}  // namespace drugie::app
