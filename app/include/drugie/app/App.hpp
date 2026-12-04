#pragma once
// Application controller: navigation history, overlay stack, input routing.
// Knows nothing about SDL: the platform feeds it ui:: events and a ui::Renderer.

#include <functional>
#include <memory>
#include <vector>

#include "drugie/app/ObjectScreen.hpp"
#include "drugie/app/Overlay.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/ui/Gestures.hpp"
#include "drugie/ui/Input.hpp"

namespace drugie::app {

class App {
public:
    App(core::Document& doc, ui::TextInputService& textInput);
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
    // the start screen with nothing to close, so the platform may exit.
    bool back();
    bool isAnimating() const;

    // ---- used by screens and overlays ---------------------------------------
    core::Document& doc() { return doc_; }
    const core::ObjectId& currentId() const { return history_.back().id; }
    bool canGoBack() const { return history_.size() > 1; }
    ui::TimeMs now() const { return now_; }

    void navigateTo(const core::ObjectId& id);
    void pushOverlay(std::unique_ptr<Overlay> overlay);

    // High-level flows (each may open several overlays in sequence).
    void beginCreate(const core::ObjectId& parent);
    void createAndName(const core::ObjectId& parent, core::ObjectKind kind);
    void editTitle(const core::ObjectId& id);
    void editBody(const core::ObjectId& id);
    void pickObject(const core::ObjectId& exclude, std::string title,
                    std::function<void(const core::ObjectId&)> onPick);
    void showMessage(std::string text);

private:
    struct HistoryEntry {
        core::ObjectId id;
        float scroll = 0.f;
    };

    Overlay* topOverlay();
    void dispatchGesture(const ui::Gesture& g);
    void pruneOverlays();
    void syncTextInput();
    void validateHistory();

    core::Document& doc_;
    ui::TextInputService& textInput_;
    ui::GestureRecognizer gestures_;
    std::vector<ui::Gesture> pending_;
    std::vector<HistoryEntry> history_;
    std::vector<std::unique_ptr<Overlay>> overlays_;
    std::unique_ptr<ObjectScreen> screen_;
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
