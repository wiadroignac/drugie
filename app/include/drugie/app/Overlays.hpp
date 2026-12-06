#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "drugie/app/App.hpp"
#include "drugie/app/Overlay.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/ui/Scroller.hpp"

namespace drugie::app {

// Bottom sheet listing the kinds allowed inside `parent` (from NestingRules).
class CreateSheet final : public Overlay {
public:
    CreateSheet(App& app, core::ObjectId parent, std::function<void(core::ObjectKind)> onPick);
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;

private:
    core::ObjectId parent_;
    std::function<void(core::ObjectKind)> onPick_;
    ui::Rect sheet_{};
    std::vector<std::pair<core::ObjectKind, ui::Rect>> rows_;
};

// Bottom sheet with a list of actions (shown on long press).
class ActionSheet final : public Overlay {
public:
    ActionSheet(App& app, std::string title, std::vector<Action> actions);
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;

private:
    std::string title_;
    std::vector<Action> actions_;
    ui::Rect sheet_{};
    std::vector<ui::Rect> rows_;
};

// Text editor card. Typing comes from the platform's text input (on-screen
// keyboard); editing happens at the end of the text. Links are atomic:
// Backspace right after a link removes the whole link, and tapping a link
// selects it so "Usuń link" can turn it back into plain text.
class TextEditor final : public Overlay {
public:
    struct Options {
        std::string label;
        std::string text;
        std::string placeholder;
        bool multiline = false;
        bool allowLinks = false;
        core::ObjectId linkExclude;  // object being edited (not offered as a link target)
    };
    TextEditor(App& app, Options options, std::function<void(std::string)> onCommit);

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    bool onKey(const ui::KeyEvent& e) override;
    void onText(const ui::TextInputEvent& e) override;
    void update(ui::TimeMs now, float dt) override;
    bool wantsTextInput() const override { return true; }
    ui::Rect textInputArea() const override { return field_; }

private:
    void commit();
    void backspace();

    Options opt_;
    std::function<void(std::string)> onCommit_;
    ui::Rect card_{}, field_{}, saveBtn_{}, cancelBtn_{}, linkBtn_{};
    std::vector<std::pair<std::size_t, ui::Rect>> linkRects_;  // link index -> screen rect
    std::optional<std::size_t> selectedLink_;
    bool caretOn_ = true;
    float caretTimer_ = 0.f;
};

// Scrollable list of every object, for inserting links / adding references.
class ObjectPicker final : public Overlay {
public:
    ObjectPicker(App& app, core::ObjectId exclude, std::string title,
                 std::function<void(const core::ObjectId&)> onPick);
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(ui::TimeMs now, float dt) override;

private:
    core::ObjectId exclude_;
    std::string title_;
    std::function<void(const core::ObjectId&)> onPick_;
    ui::Scroller scroller_;
    ui::Rect card_{}, list_{};
    std::vector<std::pair<core::ObjectId, ui::Rect>> rows_;
};

}  // namespace drugie::app
