#pragma once
// The 2D canvas of an object that has one (core::hasCanvas): a task (a card
// on the timeline opens its canvas), a mind map or a thought. The one canvas
// object of the app: unbounded (those) or bounded (setBounded: today's canvas
// of the timeline, a fixed size). On a bounded canvas the touching rules
// (CanvasLayout) do not apply: elements stand anywhere inside its edges; it
// has no description card nor top bar, and (on the timeline) everything that
// is ticked off gets a checkbox in its corner. Everything else is the same.
//
// Every canvas shows its host's description card: title, text with links,
// relations (each removable with ×) and, for a task, its deadline and
// "Nadzadanie". On a task's canvas the card is a widget like the others. On a
// mind map or a thought the map itself (the interactive fractal of branches)
// is pinned in the middle with the description above it, and the notes sit
// on the canvas around it.
//
// Widgets on a task's canvas:
//   list      - column of task rows; scrolls inside when it has more rows
//               than its limit (TaskList::rowLimit, 7 by default)
//   calendar  - grid of weeks (Calendar::weeks, 6 by default), weekends
//               shaded, events as marks (their names when zoomed in)
//   mind map  - the fractal itself, without a card (branch names when zoomed in)
//   note      - title and the text, one line per paragraph, scaled so the
//               longest line fills the width but at most ~30% smaller than
//               the title; the corner handle resizes it (the width sets the
//               text size, a text taller than the note scrolls inside)
//   task      - card of a sub-task (tap opens its own canvas)
//   agenda    - "lista terminów": the next dated tasks and events of its
//               neighbours (core::agendaItems), chronologically; overdue in red
//
// Long-press a widget, a list row or a thought to move it (padding and
// touching rules: CanvasLayout.hpp); it is drawn see-through while carried.
// With the finger over another element the
// dragged one goes inside it (if its kind fits there; otherwise the element is
// shown red and nothing happens), the layout does not move: a task card or a
// list row (into that task; a task dragged onto the edge of a row goes between
// rows instead), a map or a thought (becomes a thought there), a list (tasks)
// or a calendar (tasks: on the day under the finger, or today). A list row dropped on free canvas becomes a
// task card. While dragging, the top bar is the drop bar: the square in its
// left corner takes the element out of the open one (App::pullOut), the rest
// is the trash. Pinch (or Ctrl + mouse wheel) zooms.

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "drugie/app/CanvasLayout.hpp"
#include "drugie/app/FractalLayout.hpp"
#include "drugie/app/Screen.hpp"
#include "drugie/app/Widgets.hpp"

namespace drugie::app {

class CanvasScreen final : public Screen {
public:
    CanvasScreen(App& app, core::ObjectId id) : Screen(app, std::move(id)) {}

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override;
    bool isAnimating() const override;
    bool cancelDrag() override;

    float zoom() const { return zoom_; }
    static constexpr float kBoundedMargin = 16.f;  // a bounded canvas's paper around where elements stand
    static constexpr float kMinZoom = 0.3f;
    static constexpr float kMaxZoom = 4.f;

    // ---- bounded: today's canvas of the timeline ------------------------------
    struct Bounded {
        ui::Vec2 size;  // canvas dp
        // What stands on it: the host's children keep their place there
        // (Object::position, inside the edges); others are shown, fixed.
        std::function<std::vector<const core::Object*>()> members;
        std::function<void()> onFab;  // the "+" button
        // Pulled firmly past its top (-1) or bottom (+1) edge: out of it (into the past / future).
        std::function<void(int)> onLeave;
        // Pulled firmly past its left (-1) or right (+1) edge.
        std::function<void(int)> onLeaveSide;
        float leftInset = 0.f;        // screen dp kept free on the left (the timeline's folded axis)
    };
    static constexpr float kLeavePull = 110.f;  // screen dp past an edge that leaves a bounded canvas
    void setBounded(Bounded b) { bounded_ = std::move(b); cameraReady_ = false; }
    bool bounded() const { return bounded_.has_value(); }
    // The part of the canvas in view (canvas coordinates).
    ui::Rect visibleCanvas() const;
    // Where everything stands (canvas coordinates), e.g. to draw it elsewhere as a preview.
    const std::vector<canvas::Item>& layoutFor(ui::Renderer& r) {
        layoutWidgets(r);
        return items_;
    }
    // At the next frame: this zoom, the canvas's top-left at `screen` (as far as its edges allow).
    void placeAt(float zoom, ui::Vec2 screen) { placeAt_ = std::make_pair(zoom, screen); }

    // ---- for the timeline: its elements look as they do on a canvas ----------
    // Starts a frame of widgets drawn elsewhere: `content` (screen) is the
    // visible area; view coordinates map to the screen around `origin` by `zoom`.
    void beginEmbedded(const ui::Rect& content, ui::Vec2 origin, float zoom);
    ui::Vec2 measureWidget(ui::Renderer& r, const core::Object& o) { return widgetSize(r, o); }
    // `r` draws in view coordinates (the caller applies the zoom).
    void drawEmbedded(ui::Renderer& r, const core::Object& o, const ui::Rect& view, bool interactive, bool lifted) {
        drawWidget(r, o, view, interactive, lifted);
    }
    // Runs a tap on a widget drawn since beginEmbedded; false when none is there.
    bool tapEmbedded(ui::Vec2 screen);
    // A task card's second line in place of its date (e.g. "zaległe"), with its colour.
    std::map<core::ObjectId, std::pair<std::string, ui::Color>> cardNotes;

private:
    struct Hit {
        enum class Kind {
            Back, Info, Fab,                       // chrome
            Open, TaskRow, TaskDone, AddTask,      // widgets
            Card, Title, Done, Body, Link, Relation, RemoveRelation, AddRelation, Deadline, SuperTask,  // description
            Stage,                                 // the pinned map of a thought's canvas
        };
        Kind kind;
        ui::Rect rect;          // screen
        core::ObjectId id;      // object acted on
        core::ObjectId widget;  // widget the hit belongs to (long press moves it; empty: none)
        bool flag = false;      // RemoveRelation: outgoing link
    };
    // Rects below are in view coordinates (unzoomed screen space, see render()).
    struct TaskSlot {
        core::ObjectId task;
        core::ObjectId list;
        ui::Rect rect;
    };
    struct ListArea {
        core::ObjectId list;
        ui::Rect rect;
    };
    struct ListView {  // the scrolling rows of a list longer than its limit
        core::ObjectId list;
        ui::Rect rows;
        float maxScroll = 0.f;
    };
    struct DaySlot {
        core::ObjectId calendar;
        core::TimeMs day = 0;  // local midnight
        ui::Rect rect;
    };
    struct MapCenter {
        core::ObjectId map;
        ui::Vec2 pos;
        float radius = 0.f;
    };
    struct DropTarget {  // where a dragged element would go
        core::ObjectId list;      // tasks: between the rows of a list
        std::size_t index = 0;
        core::ObjectId calendar;  // tasks: on a day
        core::TimeMs day = 0;
        core::ObjectId into;      // inside this element (task card or row, map centre, thought)
        ui::Rect intoRect{};      // its highlight (view): a rect, or a circle when intoRadius > 0
        ui::Vec2 intoCenter{};
        float intoRadius = 0.f;
        core::ObjectId refused;   // under the finger, but cannot hold it (shown red; nothing happens)
        bool any() const { return !list.empty() || !calendar.empty() || !into.empty(); }
    };
    struct WidgetDrag {
        std::size_t index = 0;
        core::ObjectId id;
        ui::Vec2 grab;    // finger minus widget top-left (view)
        ui::Vec2 finger;  // screen
        ui::Vec2 start;   // screen, where the long press happened
        bool moved = false;  // edge auto-panning starts only after a real move
        std::vector<canvas::Item> preview;  // layout if dropped now
        widgets::DropZone zone = widgets::DropZone::None;
        DropTarget target;
        bool overElement = false;  // finger over another element: goes inside it, the layout stays
    };
    struct TaskDrag {
        core::ObjectId task;
        core::ObjectId fromList;
        ui::Vec2 grab;  // view
        ui::Vec2 finger;
        ui::Vec2 start;
        bool moved = false;
        ui::Vec2 size;
        DropTarget target;
        bool toCanvas = false;  // over free canvas: becomes a task card
        widgets::DropZone zone = widgets::DropZone::None;
    };
    struct ThoughtDrag {  // a branch of the pinned map (released unmoved: its actions)
        core::ObjectId id;
        ui::Vec2 finger;
        ui::Vec2 start;
        bool moved = false;
        DropTarget target;
        widgets::DropZone zone = widgets::DropZone::None;
    };

    // canvas -> view: as if unzoomed; view -> screen: zoomed around origin_.
    ui::Vec2 toView(ui::Vec2 c) const { return {origin_.x + c.x - camera_.x, origin_.y + c.y - camera_.y}; }
    ui::Vec2 toCanvas(ui::Vec2 v) const { return {v.x - origin_.x + camera_.x, v.y - origin_.y + camera_.y}; }
    ui::Rect toView(const ui::Rect& c) const {
        const ui::Vec2 p = toView(ui::Vec2{c.x, c.y});
        return {p.x, p.y, c.w, c.h};
    }
    ui::Vec2 viewToScreen(ui::Vec2 v) const { return origin_ + (v - origin_) * zoom_; }
    ui::Vec2 screenToView(ui::Vec2 s) const { return origin_ + (s - origin_) * (1.f / zoom_); }
    ui::Rect viewToScreen(const ui::Rect& v) const {
        const ui::Vec2 p = viewToScreen(ui::Vec2{v.x, v.y});
        return {p.x, p.y, v.w * zoom_, v.h * zoom_};
    }

    bool isMindHost() const;
    void drawAgenda(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    float stageSide() const;
    ui::Vec2 widgetSize(ui::Renderer& r, const core::Object& o);
    void layoutWidgets(ui::Renderer& r);
    void persist(const std::vector<canvas::Item>& items);
    // Keeps the content reachable; `slack` lets the camera go a bit further (while dragging).
    void clampCamera(float slack = 0.f);
    void zoomAt(ui::Vec2 screen, float factor);

    void drawWidget(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive, bool lifted);
    void drawWidgetBody(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive, bool lifted);
    void drawHeader(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, std::string_view trailing,
                    float inset = 14.f);
    void drawList(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    void drawCalendar(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    enum class MapLook { Normal, Lifted, Ghost };
    void drawMindMap(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, MapLook look);
    void drawNote(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    void drawTaskCard(ui::Renderer& r, const core::Object& t, const ui::Rect& rect, bool interactive);
    void drawTaskRow(ui::Renderer& r, const core::Object& t, const ui::Rect& row, bool lifted);
    // Description card of the host; returns its height (draws only when `paint`).
    float descCard(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool paint, bool interactive);
    void drawStage(ui::Renderer& r, const ui::Rect& rect);
    void drawInsertMarker(ui::Renderer& r, const DropTarget& t, const core::ObjectId& moving);
    int stageNodeAt(ui::Vec2 view) const;
    void showThoughtActions(const core::ObjectId& id, bool isCenter);

    void addHit(Hit::Kind kind, const ui::Rect& view, core::ObjectId id, core::ObjectId widget = {}, bool flag = false);
    void runTap(const Hit& hit, ui::Vec2 pos);
    std::optional<Hit> hitTest(ui::Vec2 p) const;
    DropTarget dropTargetAt(ui::Vec2 view, const core::ObjectId& moving) const;
    // Is the finger (view) over an element of the canvas other than `moving` (unpushed layout)?
    bool overElement(ui::Vec2 view, const core::ObjectId& moving) const;
    void updateDrag();
    void scheduleOnDay(const core::ObjectId& task, const core::ObjectId& calendar, core::TimeMs day);
    void finishWidgetDrag(const WidgetDrag& d);
    void finishTaskDrag(const TaskDrag& d);
    void finishThoughtDrag(const ThoughtDrag& d);
    bool dragging() const { return widgetDrag_ || taskDrag_ || thoughtDrag_; }
    // What the pull-out square would take out, and of what (empty: nothing).
    std::pair<core::ObjectId, core::ObjectId> pullOutSubject() const;
    bool isInside(const core::ObjectId& id, const core::ObjectId& ancestor) const;
    void drawDropHighlight(ui::Renderer& r, const DropTarget& t);

    ui::Rect viewport_{}, content_{};
    widgets::DragBar dragBar_{};
    ui::Insets safe_{};
    ui::Vec2 origin_{};
    ui::Vec2 camera_{};
    ui::Vec2 velocity_{};
    float zoom_ = 1.f;
    bool cameraReady_ = false;
    bool panning_ = false;
    bool pinching_ = false;
    core::ObjectId panList_;  // list scrolled by the current pan
    std::map<core::ObjectId, float> listScroll_;
    std::vector<canvas::Item> items_;
    std::vector<Hit> hits_;
    std::vector<TaskSlot> taskSlots_;
    std::vector<ListArea> listAreas_;
    std::vector<ListView> listViews_;
    std::vector<DaySlot> daySlots_;
    std::vector<MapCenter> mapCenters_;
    std::vector<fractal::Node> stageNodes_;              // view coordinates
    std::vector<std::pair<int, ui::Rect>> stageLabels_;  // node index -> label (view)
    std::optional<WidgetDrag> widgetDrag_;
    std::optional<TaskDrag> taskDrag_;
    std::optional<ThoughtDrag> thoughtDrag_;
    struct Resize {  // a note resized by its corner handle
        core::ObjectId id;
        ui::Vec2 size;
    };
    std::vector<std::pair<core::ObjectId, ui::Rect>> resizeHandles_;  // view
    std::optional<Resize> resize_;
    bool embedded_ = false;  // drawing for the timeline (no resize handles)
    std::optional<Bounded> bounded_;
    float pullY_ = 0.f;  // bounded: screen dp pulled past the top (< 0) or bottom (> 0) edge
    float pullX_ = 0.f;  // bounded: the same past the left (< 0) or right (> 0) edge
    std::optional<std::pair<float, ui::Vec2>> placeAt_;
};

}  // namespace drugie::app
