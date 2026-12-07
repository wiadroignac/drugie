#pragma once
// Full month view of a calendar: a grid of days with event names, and the
// agenda of the selected day below it.
//
//   tap a day          select it (the agenda and "+" use it)
//   tap an event       open the task
//   long-press event   drag it to another day (keeps its time); drop on the
//                      red top bar to delete
//   swipe sideways     previous / next month (or the ‹ › buttons)

#include <optional>
#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/Scroller.hpp"

namespace drugie::app {

class CalendarScreen final : public Screen {
public:
    CalendarScreen(App& app, core::ObjectId id);

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override;
    bool isAnimating() const override { return agenda_.animating() || drag_.has_value(); }
    bool cancelDrag() override;
    std::optional<ui::Vec2> dragCursor() const override {
        if (!drag_) return std::nullopt;
        return drag_->dot();
    }

    // Shown month (for tests and the platform-independent UI).
    int year() const { return year_; }
    int month() const { return month_; }

private:
    struct Hit {
        enum class Kind { Back, Info, Fab, PrevMonth, NextMonth, Today, Day, Event, EventDone, AddEvent };
        Kind kind;
        ui::Rect rect;
        core::ObjectId id;
        core::TimeMs day = 0;
    };
    struct DayCell {
        core::TimeMs day = 0;
        ui::Rect rect;
    };
    struct Drag {
        core::ObjectId task;
        ui::Vec2 finger;
        ui::Vec2 grab;
        ui::Vec2 size;
        core::TimeMs targetDay = 0;
        widgets::DropZone zone = widgets::DropZone::None;
        widgets::DotSide side = widgets::DotSide::Right;  // its cursor dot: drops aim with it
        ui::Vec2 dot() const { return finger - grab + widgets::dragDotOffset(size, side); }
    };

    void shiftMonth(int delta);
    void drawEventChip(ui::Renderer& r, const core::Object& t, const ui::Rect& rect, bool lifted);
    void addHit(Hit::Kind kind, const ui::Rect& rect, core::ObjectId id = {}, core::TimeMs day = 0);
    std::optional<Hit> hitTest(ui::Vec2 p) const;
    void updateDrag();

    int year_ = 1970, month_ = 1;
    core::TimeMs selected_ = 0;  // local midnight of the selected day
    ui::Scroller agenda_;
    ui::Rect viewport_{}, grid_{}, agendaRect_{};
    widgets::DragBar dragBar_{};
    std::vector<Hit> hits_;
    std::vector<DayCell> cells_;
    std::optional<Drag> drag_;
    bool panning_ = false;
    bool panInGrid_ = false;
    float swipeDx_ = 0.f;
};

}  // namespace drugie::app
