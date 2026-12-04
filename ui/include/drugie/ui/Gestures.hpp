#pragma once
// Turns raw pointer events into touch gestures:
//   Tap        - press and release without moving
//   Pan        - move beyond the slop before the long-press delay (scrolling)
//   LongPress  - hold still for longPressMs; further movement becomes Drag
//   Drag/DragEnd - movement after a long press (drag-and-drop reordering)

#include <vector>

#include "drugie/ui/Input.hpp"

namespace drugie::ui {

struct Gesture {
    enum class Type { Tap, LongPress, Drag, DragEnd, Pan, PanEnd, Cancel };
    Type type;
    Vec2 pos;          // current position
    Vec2 delta;        // movement since the previous event (Pan / Drag)
    Vec2 velocity;     // dp per second (PanEnd), for fling scrolling
};

struct GestureConfig {
    float touchSlop = 8.f;         // dp
    TimeMs longPressMs = 450;
};

class GestureRecognizer {
public:
    explicit GestureRecognizer(GestureConfig config = {}) : config_(config) {}

    void onPointer(const PointerEvent& e, std::vector<Gesture>& out);
    // Call every frame; emits LongPress once the hold time has elapsed.
    void update(TimeMs now, std::vector<Gesture>& out);
    void reset();

    bool isPressed() const { return state_ != State::Idle; }

private:
    enum class State { Idle, Pressed, Panning, Dragging };

    GestureConfig config_;
    State state_ = State::Idle;
    std::int64_t pointer_ = 0;
    Vec2 start_{}, last_{};
    TimeMs downTime_ = 0, lastTime_ = 0;
    Vec2 velocity_{};
};

}  // namespace drugie::ui
