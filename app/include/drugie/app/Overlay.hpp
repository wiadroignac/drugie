#pragma once

#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Input.hpp"
#include "drugie/ui/Renderer.hpp"

namespace drugie::app {

class App;

// A modal layer above the current screen (bottom sheet, editor, picker).
class Overlay {
public:
    explicit Overlay(App& app) : app_(app) {}
    virtual ~Overlay() = default;

    virtual void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) = 0;
    virtual void onGesture(const ui::Gesture&) {}
    virtual void onScroll(const ui::ScrollEvent&) {}
    // Return false to let the App apply the default (Back closes the overlay).
    virtual bool onKey(const ui::KeyEvent&) { return false; }
    virtual void onText(const ui::TextInputEvent&) {}
    virtual void update(ui::TimeMs /*now*/, float /*dt*/) {}

    // When true while on top, the App shows the on-screen keyboard.
    virtual bool wantsTextInput() const { return false; }
    virtual ui::Rect textInputArea() const { return {}; }

    void close() { closed_ = true; }
    bool isClosed() const { return closed_; }

protected:
    App& app_;

private:
    bool closed_ = false;
};

}  // namespace drugie::app
