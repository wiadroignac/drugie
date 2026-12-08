#pragma once
// The timeline (core::ObjectKind::Timeline, the only one): the start view of
// the app, above the recursive elements: its tasks open their canvases (there
// is no single general task; the root object only holds the timeline).
//
// One continuous hour axis runs top to bottom through every day; days change
// at Timeline::dayStartHour (4:00 by default). Scrolling stays inside the shown
// day: going on to the next or the previous day takes a firmer pull past its
// edge (a rubber band that turns the page when pulled far enough). Away from
// the next 24 hours a round button with an arrow, centred at the top or the
// bottom, brings the present back.
//
// The present (now until the end of today) has the strongest colours and a
// pink axis; the past and the future are a little paler, each its own way.
//
//   left of the axis  - events: the phone's calendars (read only) and the
//                       app's own (core::ObjectKind::Event); a short event or
//                       one among overlapping ones has a flag (a line at its
//                       start, the time above it, the name and length below)
//   right of the axis - tasks and notes, placed by core::timelinePlaces: on
//                       the axis at their deadline hour, or moving along with
//                       the present (tasks and notes on the timeline without a
//                       deadline, overdue tasks), or waiting on a later day
//
// Tapping free space right of the axis adds a task or a note there (not in the
// past; in the present it starts moving with it at once, on a later day from
// that day on); tapping the axis's left side adds an event at that time.
// Long-press a card that is not fixed to the axis to move it sideways or (a
// task or note without a deadline) to a later day. The past leaves the
// timeline after Timeline::fadeHours (24: never).

#include <optional>
#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/DeviceCalendar.hpp"

namespace drugie::app {

class TimelineScreen final : public Screen {
public:
    TimelineScreen(App& app, core::ObjectId id) : Screen(app, std::move(id)) {}

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override;
    bool isAnimating() const override;
    bool cancelDrag() override;

    static constexpr float kHourH = 48.f;      // one hour on the axis
    static constexpr float kPageDist = 150.f;  // pull past a day's edge that turns to the next one

    // The day shown (its start, at Timeline::dayStartHour) and the time at
    // the top of the view; also for the tests.
    core::TimeMs shownDay() const { return day_; }
    core::TimeMs topTime() const { return static_cast<core::TimeMs>(top_); }
    // Back to the present (the round arrow button).
    void showNow();

private:
    enum class Zone { Past, Present, Future };
    struct Hit {
        enum class Kind { Info, Fab, Now, Open, Done, Lane, Free, DeviceEvent };
        Kind kind;
        ui::Rect rect;
        core::ObjectId id;
        int index = -1;        // DeviceEvent: index in device_
        bool movable = false;  // Open: a long press moves the card
    };
    struct Card {
        core::TimelinePlace place;
        ui::Rect rect;  // screen
        Zone zone = Zone::Present;
    };
    struct Drag {
        core::ObjectId id;
        ui::Vec2 grab;  // finger minus the card's top-left
        ui::Vec2 finger;
        ui::Vec2 size;
        bool moved = false;
    };
    struct Span {  // an event on the lane, within one day
        core::TimeMs start = 0, end = 0;
        std::string title;
        ui::Color color{};
        core::ObjectId id;  // the app's own event (empty: the phone's, see `device`)
        int device = -1;
        bool allDay = false;
    };

    int dayHour() const;
    core::TimeMs dayEnd(core::TimeMs dayStart) const;
    double msPerDp() const;
    float yOf(core::TimeMs t) const;
    core::TimeMs timeAt(float y) const;
    Zone zoneOf(core::TimeMs t) const;
    float opacity(Zone z) const;
    double minTop(core::TimeMs day) const;
    double maxTop(core::TimeMs day) const;
    void startAt(core::TimeMs day, double top);  // animates there
    void turnDay(int dir);
    std::vector<Span> spansOf(core::TimeMs day);

    void drawBands(ui::Renderer& r);
    void drawAxis(ui::Renderer& r);
    void drawDay(ui::Renderer& r, core::TimeMs day);       // its line and events
    void drawDayLabel(ui::Renderer& r, core::TimeMs day);  // its dot and name, over the axis
    void layoutCards(ui::Renderer& r);
    // `lifted`: the copy under the finger while it is moved (no connector, no hits).
    void drawCard(ui::Renderer& r, const Card& c, bool lifted);
    void drawTopBar(ui::Renderer& r);
    void addHit(Hit h);
    std::optional<Hit> hitAt(ui::Vec2 p) const;
    void createAt(ui::Vec2 p);
    void finishDrag();
    void panBy(float dy, float dx);
    void releasePan(float velocityY);

    ui::Rect viewport_{}, content_{};
    ui::Insets safe_{};
    bool ready_ = false;
    core::TimeMs day_ = 0;     // the day shown (its start)
    double top_ = 0.0;         // time at the top of content_ (ms)
    double target_ = 0.0;      // animating towards this top
    bool animating_ = false;
    float velocity_ = 0.f;     // fling, dp/s towards later times
    bool panning_ = false;
    float raw_ = 0.f;          // while panning: dp past minTop, unclamped (the rubber band uses it)
    float wheelOver_ = 0.f;    // mouse wheel pushed past a day's edge
    float camX_ = 0.f;         // sideways scroll (cards moved far to the right)
    float maxCamX_ = 0.f;
    float ax_ = 0.f, x0_ = 0.f, cardW_ = 0.f;  // axis, first card column (screen, without camX_)
    std::vector<Card> cards_;
    std::vector<ui::DeviceEvent> device_;  // the phone's events drawn this frame
    std::vector<Hit> hits_;
    std::optional<Drag> drag_;
};

}  // namespace drugie::app
