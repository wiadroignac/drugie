#pragma once
// Vertical scroll state with touch panning, fling inertia and clamping.

#include <algorithm>
#include <cmath>

namespace drugie::ui {

struct Scroller {
    float offset = 0.f;    // how far the content is scrolled (>= 0)
    float velocity = 0.f;  // dp/s, positive scrolls content down the page (offset grows)
    float contentHeight = 0.f;
    float viewHeight = 0.f;

    float maxOffset() const { return std::max(0.f, contentHeight - viewHeight); }
    void clamp() { offset = std::clamp(offset, 0.f, maxOffset()); }

    // Finger moved by `dy` (positive = finger moved down = content follows down).
    void pan(float dy) {
        velocity = 0.f;
        offset -= dy;
        clamp();
    }
    void fling(float fingerVelocityY) { velocity = -fingerVelocityY; }
    void stop() { velocity = 0.f; }

    bool animating() const { return std::fabs(velocity) > 5.f; }

    void update(float dtSeconds) {
        if (!animating()) {
            velocity = 0.f;
            return;
        }
        offset += velocity * dtSeconds;
        velocity *= std::pow(0.05f, dtSeconds);  // ~95% decay per second
        if (offset < 0.f || offset > maxOffset()) velocity = 0.f;
        clamp();
    }
};

}  // namespace drugie::ui
