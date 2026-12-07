#include "drugie/ui/Gestures.hpp"

#include <algorithm>
#include <cmath>

namespace drugie::ui {

void GestureRecognizer::reset() {
    state_ = State::Idle;
    velocity_ = {};
    down_ = 0;
}

namespace {
Vec2 mid(Vec2 a, Vec2 b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }
float dist(Vec2 a, Vec2 b) { return std::max(1.f, std::hypot(a.x - b.x, a.y - b.y)); }
}  // namespace

void GestureRecognizer::onPointer(const PointerEvent& e, std::vector<Gesture>& out) {
    using T = PointerEvent::Type;
    if (e.type == T::Down) {
        ++down_;
        if (state_ == State::Pressed || state_ == State::Panning) {
            // Second finger: the press or pan becomes a pinch.
            if (state_ == State::Panning) out.push_back({Gesture::Type::PanEnd, last_, {}, {}});
            state_ = State::Pinching;
            second_ = e.pointerId;
            secondPos_ = e.pos;
            return;
        }
        if (state_ != State::Idle) return;  // more fingers during a drag or pinch are ignored
        down_ = 1;
        state_ = State::Pressed;
        pointer_ = e.pointerId;
        start_ = last_ = e.pos;
        downTime_ = lastTime_ = e.timeMs;
        velocity_ = {};
        return;
    }
    if (state_ == State::Pinching && (e.pointerId == pointer_ || e.pointerId == second_)) {
        const Vec2 a0 = last_, b0 = secondPos_;
        if (e.pointerId == pointer_) last_ = e.pos;
        else secondPos_ = e.pos;
        if (e.type == T::Move) {
            const Vec2 m = mid(last_, secondPos_);
            out.push_back({Gesture::Type::Pinch, m, m - mid(a0, b0), {}, dist(last_, secondPos_) / dist(a0, b0)});
            return;
        }
        // One finger lifted: the pinch ends; the rest of the touch is ignored.
        out.push_back({Gesture::Type::PinchEnd, mid(last_, secondPos_), {}, {}});
        down_ = std::max(0, down_ - 1);
        state_ = down_ > 0 ? State::Finishing : State::Idle;
        return;
    }
    if (e.type == T::Up || e.type == T::Cancel) {
        if (state_ == State::Finishing) {
            down_ = std::max(0, down_ - 1);
            if (down_ == 0) state_ = State::Idle;
            return;
        }
        if (e.pointerId != pointer_) down_ = std::max(0, down_ - 1);
    }
    if (state_ == State::Idle || state_ == State::Finishing || e.pointerId != pointer_) return;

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
            default: break;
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
        default: break;
    }
    down_ = std::max(0, down_ - 1);
    state_ = down_ > 0 ? State::Finishing : State::Idle;
}

void GestureRecognizer::update(TimeMs now, std::vector<Gesture>& out) {
    if (state_ == State::Pressed && now >= downTime_ + config_.longPressMs) {
        state_ = State::Dragging;
        out.push_back({Gesture::Type::LongPress, last_, {}, {}});
    }
}

}  // namespace drugie::ui
