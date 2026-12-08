#pragma once
// A Renderer that draws through another one with every colour's opacity
// multiplied by `opacity` (0..1): what it draws is see-through, e.g. an
// element being dragged, so what lies under it stays visible.

#include <algorithm>
#include <cstdint>

#include "drugie/ui/Renderer.hpp"

namespace drugie::ui {

class AlphaRenderer final : public Renderer {
public:
    AlphaRenderer(Renderer& base, float opacity) : base_(base), opacity_(std::clamp(opacity, 0.f, 1.f)) {}

    void clear(Color color) override { base_.clear(color); }
    void fillRect(const Rect& rect, Color color) override { base_.fillRect(rect, fade(color)); }
    void fillRoundedRect(const Rect& rect, float radius, Color color) override {
        base_.fillRoundedRect(rect, radius, fade(color));
    }
    void drawLine(Vec2 a, Vec2 b, float width, Color color) override { base_.drawLine(a, b, width, fade(color)); }
    void drawText(std::string_view text, Vec2 topLeft, TextStyle style, Color color) override {
        base_.drawText(text, topLeft, style, fade(color));
    }
    void drawTextScaled(std::string_view text, Vec2 topLeft, TextStyle style, Color color, float scale) override {
        base_.drawTextScaled(text, topLeft, style, fade(color), scale);
    }
    Vec2 measureText(std::string_view text, TextStyle style) override { return base_.measureText(text, style); }
    float lineHeight(TextStyle style) override { return base_.lineHeight(style); }
    void pushClip(const Rect& rect) override { base_.pushClip(rect); }
    void popClip() override { base_.popClip(); }

private:
    Color fade(Color c) const {
        return c.withAlpha(static_cast<std::uint8_t>(static_cast<float>(c.a) * opacity_ + 0.5f));
    }

    Renderer& base_;
    float opacity_;
};

}  // namespace drugie::ui
