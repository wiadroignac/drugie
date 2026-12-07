#pragma once
// Platform-neutral input events. The platform layer translates SDL touch
// (finger) and mouse events into PointerEvents, so the app treats a finger
// and a mouse button identically.

#include <cstdint>
#include <string>

#include "drugie/ui/Geometry.hpp"

namespace drugie::ui {

using TimeMs = std::uint64_t;  // monotonic milliseconds

struct PointerEvent {
    enum class Type { Down, Move, Up, Cancel };
    Type type;
    std::int64_t pointerId;  // finger id, or -1 for the mouse
    Vec2 pos;                // dp
    TimeMs timeMs;
};

struct ScrollEvent {
    Vec2 pos;
    float dy;  // dp, positive = content moves down (wheel up)
    bool zoom = false;  // Ctrl held: zoom in (dy > 0) or out instead of scrolling
};

enum class Key { Back, Enter, Backspace, Delete, Tab, Up, Down, Left, Right, Home, End, Other };

struct KeyEvent {
    Key key;
    bool shift = false;
};

struct TextInputEvent {
    std::string text;  // UTF-8
};

// Platform services the app may request (implemented in platform/sdl3).
class TextInputService {
public:
    virtual ~TextInputService() = default;
    // Shows the on-screen keyboard; `area` is where the edited text is, so the
    // OS can keep it visible.
    virtual void startTextInput(const Rect& area) = 0;
    virtual void stopTextInput() = 0;
};

}  // namespace drugie::ui
