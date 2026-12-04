#include "drugie/ui/Gestures.hpp"

#include <cmath>

namespace drugie::ui {

void GestureRecognizer::reset() {
    state_ = State::Idle;
    velocity_ = {};
}

void GestureRecognizer::onPointer(const PointerEvent& e, std::vector<Gesture>& out) {
    using T = PointerEvent::Type;
    if (e.type == T::Down) {
        if (state_ != State::Idle) return;  // single-pointer recogniser: ignore extra fingers
        state_ = State::Pressed;
        pointer_ = e.pointerId;
        start_ = last_ = e.pos;
        downTime_ = lastTime_ = e.timeMs;
        velocity_ = {};
        return;
    }
    if (state_ == State::Idle || e.pointerId != pointer_) return;

    const Vec2 delta = e.pos - last_;
    if (e.type == T::Move) {
        const TimeMs dt = e.timeMs > lastTime_ ? e.timeMs - lastTime_ : 1;
        const Vec2 instant = delta * (1000.f / static_cast<float>(dt));
        velocity_ = velocity_ * 0.6f + instant * 0.4f;  // smoothed
        lastTime_ = e.timeMs;

        switch (state_) {
            case State::Pressed: {
                const Vec2 d = e.pos - start_;
                if (std::hypot(d.x, d.y) > config_.touchSlop) {
                    state_ = State::Panning;
                    out.push_back({Gesture::Type::Pan, e.pos, e.pos - start_, {}});
                }
                break;
            }
            case State::Panning: out.push_back({Gesture::Type::Pan, e.pos, delta, {}}); break;
            case State::Dragging: out.push_back({Gesture::Type::Drag, e.pos, delta, {}}); break;
            case State::Idle: break;
        }
        last_ = e.pos;
        return;
    }

    // Up or Cancel
    const bool cancel = e.type == T::Cancel;
    switch (state_) {
        case State::Pressed:
            out.push_back({cancel ? Gesture::Type::Cancel : Gesture::Type::Tap, e.pos, {}, {}});
            break;
        case State::Panning: {
            // A finger that stopped before lifting should not fling.
            const bool stale = e.timeMs > lastTime_ + 80;
            out.push_back({Gesture::Type::PanEnd, e.pos, {}, stale || cancel ? Vec2{} : velocity_});
            break;
        }
        case State::Dragging:
            out.push_back({cancel ? Gesture::Type::Cancel : Gesture::Type::DragEnd, e.pos, {}, {}});
            break;
        case State::Idle: break;
    }
    state_ = State::Idle;
}

void GestureRecognizer::update(TimeMs now, std::vector<Gesture>& out) {
    if (state_ == State::Pressed && now >= downTime_ + config_.longPressMs) {
        state_ = State::Dragging;
        out.push_back({Gesture::Type::LongPress, last_, {}, {}});
    }
}

}  // namespace drugie::ui
