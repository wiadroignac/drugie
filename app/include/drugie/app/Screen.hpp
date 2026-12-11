#pragma once
// A full-screen view of one object. The App keeps a stack of screens
// (navigation history); each screen keeps its own scroll / camera state.
//
//   Timeline            -> TimelineScreen (the start view: the continuous hour axis)
//   Task                -> CanvasScreen   (2D canvas of widgets)
//   MindMap / MindNode  -> CanvasScreen   (pinned fractal of branches, notes around)
//   Calendar            -> CalendarScreen (month view)
//   Agenda / Event      -> ObjectScreen
//   TaskList / Note     -> ObjectScreen   (tiles / text)
//   any object, details -> ObjectScreen   (title, description, links, notes)

#include <optional>

#include "drugie/core/Document.hpp"
#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Input.hpp"
#include "drugie/ui/Renderer.hpp"

namespace drugie::app {

class App;

class Screen {
public:
    Screen(App& app, core::ObjectId id) : app_(app), id_(std::move(id)) {}
    virtual ~Screen() = default;

    const core::ObjectId& objectId() const { return id_; }
    // True for the "details" page of an object (as opposed to its main view).
    virtual bool isDetails() const { return false; }

    virtual void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) = 0;
    virtual void onGesture(const ui::Gesture& g) = 0;
    virtual void onScroll(const ui::ScrollEvent&) {}
    virtual void update(float /*dt*/) {}
    virtual bool isAnimating() const { return false; }
    // Cancels an ongoing drag; returns true if there was one.
    virtual bool cancelDrag() { return false; }
    // Back pressed (after cancelDrag): true when the screen used it itself.
    virtual bool handleBack() { return false; }

protected:
    App& app_;
    core::ObjectId id_;
};

}  // namespace drugie::app
