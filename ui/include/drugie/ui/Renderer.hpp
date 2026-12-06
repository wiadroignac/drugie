#pragma once
// Abstract drawing surface. The app layer draws only through this interface;
// platform/sdl3 provides the SDL_Renderer implementation. A desktop build can
// reuse it or supply another backend.

#include <string_view>

#include "drugie/ui/Geometry.hpp"

namespace drugie::ui {

enum class TextStyle { Caption, Body, BodyBold, Title };

class Renderer {
public:
    virtual ~Renderer() = default;

    virtual void clear(Color color) = 0;
    virtual void fillRect(const Rect& rect, Color color) = 0;
    virtual void fillRoundedRect(const Rect& rect, float radius, Color color) = 0;
    virtual void drawLine(Vec2 a, Vec2 b, float width, Color color) = 0;

    // `topLeft` is the top of the line box (not the baseline).
    virtual void drawText(std::string_view text, Vec2 topLeft, TextStyle style, Color color) = 0;
    virtual Vec2 measureText(std::string_view text, TextStyle style) = 0;
    virtual float lineHeight(TextStyle style) = 0;
    // Text drawn at `scale` × its normal size (measurements scale linearly).
    // Backends that cannot scale text may ignore `scale`.
    virtual void drawTextScaled(std::string_view text, Vec2 topLeft, TextStyle style, Color color, float scale) {
        (void)scale;
        drawText(text, topLeft, style, color);
    }

    // Clip rectangles nest (each push intersects with the current one).
    virtual void pushClip(const Rect& rect) = 0;
    virtual void popClip() = 0;
};

}  // namespace drugie::ui
