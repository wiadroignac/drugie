#pragma once
// Application controller: navigation history (a stack of screens), overlay
// stack, input routing. Knows nothing about SDL: the platform feeds it ui::
// events and a ui::Renderer.

#include <functional>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "drugie/app/Overlay.hpp"
#include "drugie/app/Screen.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/ui/DeviceCalendar.hpp"
#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Input.hpp"

namespace drugie::app {

struct Action {
    std::string label;
    std::function<void()> run;
    bool danger = false;
};

// Kind `self` takes inside a parent of kind `parent` (a map put in a thought
// becomes a thought, a thought put in a task becomes a map), if allowed at all.
std::optional<core::ObjectKind> kindInside(core::ObjectKind self, core::ObjectKind parent);

class App {
public:
    // `calendar`: the phone's calendars (none on the desktop).
    App(core::Document& doc, ui::TextInputService& textInput, ui::DeviceCalendarService* calendar = nullptr);
    ~App();

    // ---- fed by the platform ------------------------------------------------
    void setViewport(float width, float height, ui::Insets safe);
    void onPointer(const ui::PointerEvent& e);
    void onScroll(const ui::ScrollEvent& e);
    void onKey(const ui::KeyEvent& e);
    void onText(const ui::TextInputEvent& e);
    void update(ui::TimeMs now);
    void render(ui::Renderer& r);
    // Handles Back (Android back button / Esc). Returns false when already at
    // the timeline (the start) with nothing to close, so the platform may exit.
    bool back();
    bool isAnimating() const;

    // ---- used by screens and overlays ---------------------------------------
    core::Document& doc() { return doc_; }
    const core::ObjectId& currentId() const { return history_.back()->objectId(); }
    Screen& currentScreen() { return *history_.back(); }
    bool canGoBack() const { return history_.size() > 1; }
    ui::TimeMs now() const { return now_; }

    // Opens the main view of an object (canvas, calendar, fractal, list, note).
    // The app starts on the timeline (the only start view; Back there leaves).
    void navigateTo(const core::ObjectId& id);
    // Events of the phone's calendars overlapping [from, to) (cached for a while).
    const std::vector<ui::DeviceEvent>& deviceEvents(core::TimeMs from, core::TimeMs to);
    // "Terminy": every deadline chronologically (pulled in from the timeline's left).
    void openDeadlines();
    // Opens the details page: title, description, links (and notes of a thought).
    void openDetails(const core::ObjectId& id);
    void pushOverlay(std::unique_ptr<Overlay> overlay);

    // High-level flows (each may open several overlays in sequence).
    void beginCreate(const core::ObjectId& parent);
    void createAndName(const core::ObjectId& parent, core::ObjectKind kind);
    // New dated task in a calendar on the given local day (09:00-10:00).
    void createEvent(const core::ObjectId& calendar, core::TimeMs dayStart);
    // New event on the timeline at `start` (an hour long): made at once and its
    // whole details page opened, the name ready to be typed in place.
    void createTimelineEvent(core::TimeMs start);
    void openNewEvent(const core::ObjectId& id);
    // New task or note on the timeline, after naming
    // it: moving with the present from `anchor` (see core::timelinePlaces),
    // at (`x`, `y`) on today's canvas (x right of the first column, y below now).
    void createOnTimeline(core::ObjectKind kind, core::TimeMs anchor, float x, float y = 0.f);
    // Timetables: a new event or task in one's cycle at `relative` (day index *
    // kDayMs + time of day), after naming it; its start day and the days it is
    // called off, from date pickers.
    void createTimetableItem(const core::ObjectId& timetable, core::ObjectKind kind, core::TimeMs relative);
    void pickTimetableStart(const core::ObjectId& timetable);
    // A dated task's display start: from that day on it shows in "Terminy" and the agendas.
    void pickDisplayStart(const core::ObjectId& task);
    void pickTimetablePause(const core::ObjectId& timetable);
    // Edits in place over `area` (screen) where the text is shown; without it a card at the top.
    void editTitle(const core::ObjectId& id, std::optional<ui::Rect> area = {});
    void editBody(const core::ObjectId& id, std::optional<ui::Rect> area = {});
    void removeLink(const core::ObjectId& source, const core::ObjectId& target);
    void removeObject(const core::ObjectId& id);
    // Ticks off or back on; ticking off something with undone tasks inside
    // asks first (DoneCheckSheet: tick them here, ignore them, or cancel).
    void toggleDone(const core::ObjectId& id);
    // Asks "Usunąć …?" first (the delete button of the details page).
    void confirmRemove(const core::ObjectId& id);
    void pickObject(const core::ObjectId& exclude, std::string title,
                    std::function<void(const core::ObjectId&)> onPick,
                    std::function<bool(const core::Object&)> filter = {});
    // Deadline for a task: date/time picker; a task outside a calendar is
    // moved into one (the only one, a picked one, or a new one), except tasks
    // on the timeline, which keep their place.
    void setDeadline(const core::ObjectId& task);
    // Names and adds a task above `task` (one on the timeline: the new one takes its place there).
    void addSuperTask(const core::ObjectId& task);
    // Mind maps as folders: a thought (or a whole map) moves under another
    // thought or map; detached, it becomes a map on the nearest task's canvas.
    void moveThoughtUp(const core::ObjectId& id);
    void moveThoughtTo(const core::ObjectId& id);
    void detachThought(const core::ObjectId& id);
    // Nesting by drag and drop. moveInto puts `id` inside `container` (a map
    // or thought becomes a thought there). The pull-out square of the drag bar
    // takes `id` out of `from` (the open element, or a thought's parent): to
    // the nearest container above `from` that can hold it.
    struct Home {
        core::ObjectId parent;
        core::ObjectKind kind;
        std::size_t index = 0;
    };
    std::optional<Home> outerHome(const core::ObjectId& id, const core::ObjectId& from) const;
    std::string pullOutLabel(const core::ObjectId& id, const core::ObjectId& from) const;
    bool pullOut(const core::ObjectId& id, const core::ObjectId& from);
    bool moveInto(const core::ObjectId& id, const core::ObjectId& container, std::size_t index = SIZE_MAX);
    void showActions(std::string title, std::vector<Action> actions);
    void showMessage(std::string text);

private:
    std::unique_ptr<Screen> makeScreen(const core::ObjectId& id, bool details);
    void pushScreen(std::unique_ptr<Screen> screen);
    void retire(std::unique_ptr<Screen> screen);
    Overlay* topOverlay();
    void dispatchGesture(const ui::Gesture& g);
    void pruneOverlays();
    void syncTextInput();
    void validateHistory();

    core::Document& doc_;
    ui::TextInputService& textInput_;
    ui::DeviceCalendarService* calendar_ = nullptr;
    struct DeviceCache {
        core::TimeMs from = 0, to = 0;
        ui::TimeMs fetched = 0;
        std::vector<ui::DeviceEvent> events;
    };
    std::vector<DeviceCache> deviceCache_;
    ui::GestureRecognizer gestures_;
    std::vector<ui::Gesture> pending_;
    std::vector<std::unique_ptr<Screen>> history_;
    // Screens removed from history while one of their own handlers may still
    // be running; destroyed at the next safe point.
    std::vector<std::unique_ptr<Screen>> retired_;
    std::vector<std::unique_ptr<Overlay>> overlays_;
    ui::Rect viewport_{};
    ui::Insets safe_{};
    ui::TimeMs now_ = 0;
    ui::TimeMs lastUpdate_ = 0;
    bool textInputActive_ = false;
    std::string message_;
    ui::TimeMs messageUntil_ = 0;
    int docListener_ = 0;
};

}  // namespace drugie::app
