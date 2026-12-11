#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "drugie/app/App.hpp"
#include "drugie/app/Overlay.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/ui/Scroller.hpp"
#include "drugie/ui/TextLayout.hpp"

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

// A month of days to tap: jumping to a day, marking the days a timetable is
// called off. `look` colours each day (local midnight); `onDay` gets the day
// tapped and returns true to close. "Gotowe" closes it.
class MonthSheet final : public Overlay {
public:
    struct DayLook {
        ui::Color fill{0, 0, 0, 0};  // a disc behind the number
        ui::Color text{0x1F, 0x23, 0x28, 255};
        bool strike = false;         // crossed out (e.g. called off)
    };
    MonthSheet(App& app, std::string title, core::TimeMs shown, std::function<bool(core::TimeMs)> onDay,
               std::function<DayLook(core::TimeMs)> look = {}, std::string hint = {});
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void setHint(std::string hint) { hint_ = std::move(hint); }

private:
    std::string title_, hint_;
    std::function<bool(core::TimeMs)> onDay_;
    std::function<DayLook(core::TimeMs)> look_;
    int year_ = 2026, month_ = 1;
    ui::Rect card_{}, prev_{}, next_{}, doneBtn_{};
    std::vector<std::pair<core::TimeMs, ui::Rect>> days_;
};

// Asked when ticking off something with undone tasks inside: those tasks as
// the rows of a list (each can be ticked off right here), then "Zignoruj
// zadania" (tick it off anyway; "Odhacz" once none is left) or "Anuluj".
class DoneCheckSheet final : public Overlay {
public:
    DoneCheckSheet(App& app, core::ObjectId id);
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;

private:
    core::ObjectId id_;
    ui::Rect sheet_{}, list_{}, okBtn_{}, cancelBtn_{};
    std::vector<std::pair<core::ObjectId, ui::Rect>> rows_;
    float scroll_ = 0.f;
};

// Text editor card. Typing comes from the platform's text input (on-screen
// keyboard) and goes in at the caret: tap the text to put the caret there,
// long-press and drag to move it, or use the arrow / Home / End keys. Links
// are atomic: the caret never stops inside one, Backspace right after a link
// removes the whole link, and tapping a link selects it so "Usuń link" can
// turn it back into plain text.
class TextEditor final : public Overlay {
public:
    struct Options {
        std::string label;
        std::string text;
        std::string placeholder;
        bool multiline = false;
        bool allowLinks = false;
        core::ObjectId linkExclude;  // object being edited (not offered as a link target)
        // Edited in place: the field lies over this (screen) rect, where the
        // text is shown, in `inlineStyle`, with "Gotowe" (and "+ Link") under
        // it; tapping elsewhere keeps the edit. Empty: a card at the top.
        std::optional<ui::Rect> inlineArea;
        ui::TextStyle inlineStyle = ui::TextStyle::Body;
    };
    TextEditor(App& app, Options options, std::function<void(std::string)> onCommit);

    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    bool onKey(const ui::KeyEvent& e) override;
    void onText(const ui::TextInputEvent& e) override;
    void update(ui::TimeMs now, float dt) override;
    bool wantsTextInput() const override { return true; }
    ui::Rect textInputArea() const override { return field_; }

    // For tests and the platform: the caret as a byte offset into the text.
    std::size_t caret() const { return caret_; }
    const std::string& text() const { return opt_.text; }

private:
    void commit();
    void backspace();
    void deleteForward();
    void insert(std::string_view s);
    void moveCaret(int dir);           // -1 / +1 code point (whole links)
    void moveCaretLine(int dir);       // -1 / +1 line
    void placeCaret(ui::Vec2 screen);  // nearest offset to a screen point
    void showCaret();

    Options opt_;
    std::function<void(std::string)> onCommit_;
    std::size_t caret_ = 0;
    float scroll_ = 0.f;
    bool caretDrag_ = false;
    bool revealCaret_ = true;  // scroll so the caret is visible at the next render
    ui::Renderer* renderer_ = nullptr;  // last renderer (to measure text in handlers)
    ui::TextBlock block_;
    ui::Vec2 origin_{};
    ui::TextStyle style_ = ui::TextStyle::Body;
    ui::Rect card_{}, field_{}, saveBtn_{}, cancelBtn_{}, linkBtn_{};
    std::vector<std::pair<std::size_t, ui::Rect>> linkRects_;  // link index -> screen rect
    std::optional<std::size_t> selectedLink_;
    bool caretOn_ = true;
    float caretTimer_ = 0.f;
};

// Scrollable list of every object, for inserting links / adding references
// (optionally only those passing `filter`, e.g. calendars or mind maps).
class ObjectPicker final : public Overlay {
public:
    using Filter = std::function<bool(const core::Object&)>;
    ObjectPicker(App& app, core::ObjectId exclude, std::string title,
                 std::function<void(const core::ObjectId&)> onPick, Filter filter = {});
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;
    void onScroll(const ui::ScrollEvent& e) override;
    void update(ui::TimeMs now, float dt) override;

private:
    core::ObjectId exclude_;
    std::string title_;
    std::function<void(const core::ObjectId&)> onPick_;
    Filter filter_;
    ui::Scroller scroller_;
    ui::Rect card_{}, list_{};
    std::vector<std::pair<core::ObjectId, ui::Rect>> rows_;
};

// Date (month grid) and time picker for a task's deadline.
class DatePicker final : public Overlay {
public:
    // `withEnd`: also the end time (an event), as a second row under the start.
    DatePicker(App& app, std::string title, core::Schedule initial, std::function<void(core::Schedule)> onPick,
               bool withEnd = false);
    void render(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe) override;
    void onGesture(const ui::Gesture& g) override;

private:
    std::string title_;
    std::function<void(core::Schedule)> onPick_;
    int year_ = 2026, month_ = 1;  // shown month
    core::TimeMs day_ = 0;         // chosen local midnight
    int minutes_ = 9 * 60;         // time of day
    core::TimeMs duration_ = 0;
    bool allDay_ = false;
    bool withEnd_ = false;
    ui::Rect card_{}, prev_{}, next_{}, minus_{}, plus_{}, endMinus_{}, endPlus_{}, allDayBtn_{}, saveBtn_{}, cancelBtn_{};
    std::vector<std::pair<core::TimeMs, ui::Rect>> days_;
};

}  // namespace drugie::app
