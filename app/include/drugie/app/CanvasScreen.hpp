#pragma once
// A task shown as a 2D canvas (the start screen is the root task's canvas).
//
// Its children are widgets placed on the canvas:
//   list      - Trello-like column of task cards (tap a card to open it,
//               long-press a card to move it to another list or onto a day
//               of a calendar widget)
//   calendar  - small month view with dots on days that have events
//   mind map  - the fractal itself, drawn straight on the canvas without a
//               card; its footprint is the box around its branches
//   note      - title and the beginning of the text
// Long-press a widget to move it. Widgets keep the enforced padding and must
// touch a neighbour (see CanvasLayout.hpp); dropping between widgets squeezes
// in. Dropping a widget or card on the red top bar deletes it.

#include <optional>
#include <vector>

#include "drugie/app/CanvasLayout.hpp"
#include "drugie/app/Screen.hpp"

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

private:
    struct Hit {
        enum class Kind { Back, Info, Fab, Open, TaskRow, TaskDone, AddTask };
        Kind kind;
        ui::Rect rect;          // screen
        core::ObjectId id;      // object acted on
        core::ObjectId widget;  // widget the hit belongs to (empty for chrome)
    };
    struct TaskSlot {
        core::ObjectId task;
        core::ObjectId list;
        ui::Rect rect;  // screen
    };
    struct ListArea {
        core::ObjectId list;
        ui::Rect rect;  // screen
    };
    struct DaySlot {
        core::ObjectId calendar;
        core::TimeMs day = 0;  // local midnight
        ui::Rect rect;         // screen
    };
    struct WidgetDrag {
        std::size_t index = 0;
        core::ObjectId id;
        ui::Vec2 grab;    // finger minus widget top-left (screen)
        ui::Vec2 finger;
        ui::Vec2 start;   // where the long press happened
        bool moved = false;  // edge auto-panning starts only after a real move
        std::vector<canvas::Item> preview;  // layout if dropped now
        bool overDelete = false;
    };
    struct TaskDrag {
        core::ObjectId task;
        core::ObjectId fromList;
        ui::Vec2 grab;
        ui::Vec2 finger;
        ui::Vec2 start;
        bool moved = false;
        ui::Vec2 size;
        core::ObjectId targetList;
        std::size_t targetIndex = 0;
        core::ObjectId targetCalendar;
        core::TimeMs targetDay = 0;
        bool overDelete = false;
    };

    ui::Vec2 toScreen(ui::Vec2 c) const { return {origin_.x + c.x - camera_.x, origin_.y + c.y - camera_.y}; }
    ui::Vec2 toCanvas(ui::Vec2 s) const { return {s.x - origin_.x + camera_.x, s.y - origin_.y + camera_.y}; }
    ui::Rect toScreen(const ui::Rect& c) const {
        const ui::Vec2 p = toScreen(ui::Vec2{c.x, c.y});
        return {p.x, p.y, c.w, c.h};
    }

    ui::Vec2 widgetSize(ui::Renderer& r, const core::Object& o);
    void layoutWidgets(ui::Renderer& r);
    void persist(const std::vector<canvas::Item>& items);
    // Keeps the content reachable; `slack` lets the camera go a bit further (while dragging).
    void clampCamera(float slack = 0.f);

    void drawWidget(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive, bool lifted);
    void drawHeader(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, std::string_view trailing);
    void drawList(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    void drawCalendar(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, bool interactive);
    enum class MapLook { Normal, Lifted, Ghost };
    void drawMindMap(ui::Renderer& r, const core::Object& o, const ui::Rect& rect, MapLook look);
    void drawNote(ui::Renderer& r, const core::Object& o, const ui::Rect& rect);
    void drawTaskRow(ui::Renderer& r, const core::Object& t, const ui::Rect& row, bool lifted);

    void addHit(Hit::Kind kind, const ui::Rect& rect, core::ObjectId id, core::ObjectId widget = {});
    std::optional<Hit> hitTest(ui::Vec2 p) const;
    void updateDrag();
    void finishWidgetDrag(const WidgetDrag& d);
    void finishTaskDrag(const TaskDrag& d);

    ui::Rect viewport_{}, content_{}, deleteZone_{};
    ui::Insets safe_{};
    ui::Vec2 origin_{};
    ui::Vec2 camera_{};
    ui::Vec2 velocity_{};
    bool cameraReady_ = false;
    std::vector<canvas::Item> items_;
    std::vector<Hit> hits_;
    std::vector<TaskSlot> taskSlots_;
    std::vector<ListArea> listAreas_;
    std::vector<DaySlot> daySlots_;
    std::optional<WidgetDrag> widgetDrag_;
    std::optional<TaskDrag> taskDrag_;
};

}  // namespace drugie::app
