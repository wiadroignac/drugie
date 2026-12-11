#pragma once
// The timeline (core::ObjectKind::Timeline, the only one): the start view of
// the app, above the recursive elements: its tasks open their canvases (there
// is no single general task; the root object only holds the timeline).
//
// One continuous hour axis runs top to bottom through every day; days change
// at Timeline::dayStartHour (4:00 by default). Scrolling between days is free;
// only leaving the present (the pink part: now and today's canvas) takes a
// firmer pull past its edge, either way (a rubber band); scrolled back onto it
// the view holds there again. Away from the next 24 hours a round button with
// an arrow, centred at the top or the bottom, brings the present back.
//
// There is no top bar: at the top, over the axis, the day at the top of the
// view in short ("Pt 11.12": pink today, grey in the past, blue later) with
// its all-day events beside it; tapping the date opens a month to jump to any
// day. The details ("i") are a floating round button in the top-right corner.
//
// The present (now until the end of today) has the strongest colours and a
// pink axis; the past and the future are a little paler, each its own way.
//
// Today is a canvas, like a task's, a full day tall, whose top edge is now:
// the axis runs on it from now (pink) to the end of today, ending in a pink
// dot, and breaks there; the next day starts at the canvas's bottom edge. The
// part of today already gone slides up out of it into the past, so the break
// grows through the day. Elements without a deadline stand anywhere on this
// canvas (Object::position: x right of the first column, y below now) and so
// move along with the present.
//
//   left of the axis  - events: the phone's calendars (read only), the app's
//                       own (core::ObjectKind::Event) and those of the active
//                       timetables, repeated (core::timetableOccurrences;
//                       their tasks hang on the axis, each occurrence ticked
//                       off on its own); a short event or
//                       one among overlapping ones has a flag (a line at its
//                       start, the time above it, the name and length below)
//   right of the axis - the elements, placed by core::timelinePlaces: on the
//                       axis at their deadline hour, or moving along with the
//                       present (everything on the timeline without a
//                       deadline, overdue tasks), or waiting on a later day.
//                       Each looks as it does on a canvas (CanvasScreen draws
//                       it: a task card, list, calendar, mind map, note,
//                       agenda); all but tasks also get a checkbox in their
//                       top-left corner to tick them off.
//
// Tapping free space right of the axis adds an element there (not in the past;
// in the present it starts moving with it at once, on a later day from that
// day on); tapping the axis's left side adds an event at that time.
// Elements stand only right of the axis (the left is for events). The view
// pans freely both ways, like a canvas. Past the left edge (further left than
// the axis and its events) a rubber band resists as at a day's edge; pulled
// far enough it opens "Terminy", every deadline chronologically
// (App::openDeadlines), unless the finger strayed more than 45 degrees from
// that pull while past the edge: then only lifting the finger allows it again.
// The axis holds only what has a deadline still ahead (and events, timetables'
// occurrences, and what was ticked off, at that moment). What moves with the
// present (elements without a deadline from their start day, overdue tasks)
// lies on today's canvas, a bounded canvas (CanvasScreen::setBounded; a day tall,
// 16:9 wide) that rests on the timeline like a sheet of paper on a table, with
// a thin shadow: right of the axis, past the dated tasks, its top at now.
// Dragged from right to left (towards the axis) it covers the view and the axis
// folds to a strip on the left, the canvas right of it; dragged back to the right
// past its left edge, a tap on the strip or Back put it down again, and a firm
// pull past its top or bottom edge puts it down into the past or the future.
// Long-press an element to move it sideways or (one without a deadline) to a
// later day; while it is carried the top bar is the trash. Pinch (or Ctrl +
// mouse wheel) zooms everything. The past leaves the timeline after
// Timeline::fadeHours (24: never).

#include <memory>
#include <optional>
#include <vector>

#include "drugie/app/EventLane.hpp"
#include "drugie/app/Screen.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/DeviceCalendar.hpp"

namespace drugie::app {

class CanvasScreen;

class TimelineScreen final : public Screen {
public:
    TimelineScreen(App& app, core::ObjectId id);
    ~TimelineScreen() override;

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override;
    bool isAnimating() const override;
    bool cancelDrag() override;
    bool handleBack() override;  // folds today's canvas back when it is out

    static constexpr float kHourH = 48.f;      // one hour on the axis, unzoomed
    static constexpr float kPageDist = 150.f;  // pull past a day's edge (on screen) that turns to the next one
    static constexpr float kDeadlinesPull = 100.f;  // pull past the left edge that opens "Terminy"
    static constexpr float kMinZoom = 0.3f;
    static constexpr float kMaxZoom = 2.5f;

    // The day in the middle of the view (its start, at Timeline::dayStartHour)
    // and the time at the top of the view; also for the tests.
    core::TimeMs shownDay() const;
    bool inPresent() const { return inNow_; }
    // To local day `dayStart` (today: back to the present).
    void jumpTo(core::TimeMs dayStart);
    // Today's canvas brought in from the left (beside the dated tasks), and away.
    void unfold();
    void fold(int dir);  // dir: 0 just away, -1 away into the past, +1 into the future
    bool unfolded() const { return slid_; }
    float canvasZoom() const;
    float sheetLeft() const { return sheetRestX(); }  // screen x of today's canvas lying at rest  // today's canvas's own zoom
    static constexpr float kNowCanvasW = 24.f * kHourH * 16.f / 9.f;  // today's canvas: a day tall, 16:9 wide
    static constexpr float kFoldedW = 56.f;                            // the folded axis
    static constexpr float kDatedScale = 0.75f * 0.7f;                 // dated tasks hang on the axis smaller
    core::TimeMs topTime() const { return timeAt(content_.y); }
    // Starts so that the elements fit the width (at most 1); pinch changes it.
    float zoom() const { return zoom_; }
    // Back to the present (the round arrow button).
    void showNow();

private:
    enum class Zone { Past, Present, Future };
    struct Hit {
        enum class Kind { Info, Fab, Now, Open, Done, OccurrenceDone, Lane, Free, DeviceEvent, Month, Sheet };
        Kind kind;
        ui::Rect rect;  // screen
        core::ObjectId id;
        int index = -1;           // DeviceEvent: index in device_
        core::TimeMs when = 0;    // OccurrenceDone: the occurrence's start
        bool screen = false;      // `rect` already on the screen (the header's chips)
    };
    struct Card {
        core::TimelinePlace place;
        ui::Rect rect;  // view
        Zone zone = Zone::Present;
        // A timetable's task, repeated: this occurrence (its own time, ticked off on its own).
        bool occurrence = false;
        core::TimeMs occEnd = 0;
        bool occDone = false;
        float scale = 1.f;  // a dated task hanging on the axis is drawn 25% smaller
    };
    struct Drag {
        core::ObjectId id;
        ui::Vec2 grab;    // finger minus the card's top-left (view)
        ui::Vec2 finger;  // screen
        ui::Vec2 size;
        bool moved = false;
        widgets::DropZone zone = widgets::DropZone::None;
    };
    using Span = lane::Span;

    int dayHour() const;
    core::TimeMs dayEnd(core::TimeMs dayStart) const;
    double msPerDp() const;  // per view dp
    // Where things are vertically ("u", view dp): time at kHourH per hour, with
    // today's break added from the end of today on (its length: today so far).
    void refreshToday();  // now and today's bounds, for this frame / event
    double uOf(core::TimeMs t) const;
    // View coordinates: unzoomed, mapped to the screen around content_'s top-left by zoom_.
    float yOf(core::TimeMs t) const;     // view y
    core::TimeMs timeAt(float y) const;  // at view y (in today's break: the end of today)
    float canvasTopY() const;            // today's canvas (view y): its top is now
    float canvasBottomY() const;         // where the next day starts
    float pinkEndY() const;              // where today's axis ends (the break starts)
    bool inCanvas(float y) const;
    ui::Vec2 toView(ui::Vec2 screen) const;
    ui::Rect toScreen(const ui::Rect& view) const;
    float viewH() const;        // content_'s height in view dp
    float visibleViewH() const; // the same above the system's bottom bar
    void zoomAt(ui::Vec2 screen, float factor);
    Zone zoneOf(core::TimeMs t) const;
    float opacity(Zone z) const;
    // The view's top while it holds to the present (now and today's canvas).
    double nowLo() const;
    double nowHi() const;
    void animateTo(double top);  // within the present while held there
    void leaveNow(int dir);      // a firm pull past its edge: free from then on
    std::vector<Span> spansOf(core::TimeMs day);

    void drawBands(ui::Renderer& r);
    void drawAxis(ui::Renderer& r);
    void drawDay(ui::Renderer& r, core::TimeMs day);       // its line and events
    void drawDayLabel(ui::Renderer& r, core::TimeMs day);  // its dot and name, over the axis
    void layoutCards(ui::Renderer& r);
    // `lifted`: the copy under the finger while it is moved (no connector, no hits).
    void drawCard(ui::Renderer& r, const Card& c, bool lifted);
    void addHit(Hit h);  // `h.rect` in view coordinates (Info, Fab, Now: screen)
    std::optional<Hit> hitAt(ui::Vec2 p) const;
    void createAt(ui::Vec2 p);
    void newFromNow(float y);  // the "+" choices: an element at `y` on today's canvas, or an event
    std::vector<const core::Object*> nowMembers();
    float sheetRestX() const;     // screen x of today's canvas's left edge, lying at rest
    float foldedRight() const;    // screen x of the folded axis's right edge
    ui::Rect sheetRect(float s) const;  // today's canvas on the screen, s of the way from rest to over the view
    void drawSheet(ui::Renderer& r);    // lying on the view (at rest or being dragged)
    void drawFoldedAxis(ui::Renderer& r);
    void drawTopBar(ui::Renderer& r, bool canvasIn);
    void finishDrag();
    void panBy(float dy, float dx, ui::Vec2 at);
    void releasePan(float velocityY);

    ui::Rect viewport_{}, content_{};
    ui::Insets safe_{};
    bool ready_ = false;
    bool inNow_ = true;        // the view holds to the present (leaving it takes a firm pull)
    double top_ = 0.0;         // u at the top of content_
    core::TimeMs nowMs_ = 0, todayStart_ = 0, todayEnd_ = 0;
    double lastNowU_ = 0.0;    // the view of today and later follows now (the canvas moves with it)
    double target_ = 0.0;      // animating towards this top
    bool animating_ = false;
    float velocity_ = 0.f;     // fling, dp/s towards later times
    bool panning_ = false;
    float raw_ = 0.f;          // while panning: dp past minTop, unclamped (the rubber band uses it)
    float rawX_ = 0.f;         // the same sideways: camX_ unclamped (below 0: pulling towards "Terminy")
    bool pullBlocked_ = false; // this pan strayed from the pull towards "Terminy" (until the finger is lifted)
    float wheelOver_ = 0.f;    // mouse wheel pushed past a day's edge
    float camX_ = 0.f;         // sideways scroll (view dp)
    float maxCamX_ = 0.f;
    float zoom_ = 1.f;
    bool pinching_ = false;
    float ax_ = 0.f, x0_ = 0.f;  // axis, first element column (view, without camX_)
    std::unique_ptr<CanvasScreen> canvas_;     // draws the elements as on a canvas
    std::unique_ptr<CanvasScreen> nowCanvas_;  // today's canvas when slid out (bounded)
    bool slid_ = false;
    float slide_ = 0.f;        // 0 away .. 1 in (follows the finger while it is being pulled in)
    bool slideDrawn_ = false;  // its last step drawn too (the platform redraws only while animating)
    bool opening_ = false;     // being dragged towards the axis (a drag that started on it)
    bool openBlocked_ = false; // that drag strayed more than 45 degrees from the left: until let go
    float carryDx_ = 0.f;      // how far it has been dragged (screen dp, < 0: left)

    widgets::DragBar dragBar_{};
    std::vector<Card> cards_;
    std::vector<ui::DeviceEvent> device_;  // the phone's events drawn this frame
    std::vector<Hit> hits_;
    std::optional<Drag> drag_;
};

}  // namespace drugie::app
