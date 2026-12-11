#pragma once
// Text-and-tiles view of an object: the main view of lists and notes, and the
// "details" page of every other object (opened with the "i" button).
//
// Layout (top to bottom): top bar with back + breadcrumb, header card (kind,
// title, done/date), body card (description with tappable links), relations
// (outgoing links + "mentioned in", each removable with ×), and the children
// that have no visual view of their own as tiles, reordered by long-press +
// drag (drop on the red zone to delete). An agenda lists its items and the
// neighbours it draws from (checkboxes); a calendar, the calendars above it
// (always shown) and below it (checkboxes); the timeline, how long the past
// stays on it, the hour a new day begins and its timetables (which repeat on
// it: checkbox, start day, called off for a while); a timetable, its length.

#include <optional>
#include <vector>

#include "drugie/app/Screen.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Renderer.hpp"
#include "drugie/ui/Scroller.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

class ObjectScreen final : public Screen {
public:
    ObjectScreen(App& app, core::ObjectId id, bool details) : Screen(app, std::move(id)), details_(details) {}

    bool isDetails() const override { return details_; }
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(float dt) override;
    bool isAnimating() const override { return scroller_.animating() || drag_.has_value(); }
    bool cancelDrag() override;
    // Starts editing the title in place as soon as the page is shown (a new event).
    void editTitleWhenShown() { editTitleOnShow_ = true; }

private:
    struct Hit {
        enum class Kind { Back, Fab, Title, Done, Body, Link, Relation, RemoveRelation, AddRelation, Tile, TileDone,
                          SettingMinus, SettingPlus, Choice, EditTime, Delete,
                          TimetableStart, TimetablePause, TimetableResume, NewTimetable,
                          DisplayStart, ClearDisplayStart };
        Kind kind;
        ui::Rect rect;        // screen coordinates
        core::ObjectId id;    // target object, if any
        bool outgoing = true; // RemoveRelation: id is the target (true) or the source (false)
    };
    struct TileSlot {
        core::ObjectId id;
        ui::Rect rect;        // content coordinates
    };
    struct Drag {
        core::ObjectId id;
        float grabOffsetY = 0.f;  // finger y minus tile top, in content coordinates
        float fingerY = 0.f;      // screen
        float fingerX = 0.f;
        std::size_t fromIndex = 0;
        std::size_t dropIndex = 0;
        core::ObjectId into;  // the tile it would go inside (dropped on a tile's middle)
        widgets::DropZone zone = widgets::DropZone::None;
    };

    // Rendering helpers; each returns the height it used.
    float drawHeader(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    float drawBody(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    float drawRelations(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    // List rows / calendar weeks stepper (nothing for other kinds).
    float drawSettings(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    // An agenda's items and sources, a calendar's calendars above / below, an event's time.
    float drawExtras(ui::Renderer& r, const core::Object& o, float x, float y, float w);
    void drawTile(ui::Renderer& r, const core::Object& child, const ui::Rect& rect, bool lifted);
    void drawTopBar(ui::Renderer& r, const core::Object& o);
    void drawFab(ui::Renderer& r);
    std::vector<const core::Object*> orderedChildren(const core::Object& o) const;
    // Child kinds listed as tiles here (others have their own visual view).
    std::vector<core::ObjectKind> tileKinds(const core::Object& o) const;
    std::size_t computeDropIndex() const;
    void updateDrag(ui::Vec2 finger);

    void addHit(Hit::Kind kind, const ui::Rect& contentRect, core::ObjectId id = {});
    std::optional<Hit> hitTest(ui::Vec2 p) const;

    bool details_ = false;
    ui::Scroller scroller_;
    ui::Rect viewport_{};
    ui::Insets safe_{};
    float contentTop_ = 0.f;  // screen y where scrolled content starts
    std::vector<Hit> hits_;
    std::vector<TileSlot> slots_;
    widgets::DragBar dragBar_{};
    std::optional<Drag> drag_;
    bool editTitleOnShow_ = false;
    ui::Rect titleRect_{};  // screen, the header card (where the title is edited in place)
};

}  // namespace drugie::app
