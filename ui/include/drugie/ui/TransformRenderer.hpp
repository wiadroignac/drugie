#pragma once
// A Renderer that draws through another one with a uniform scale and offset:
// screen = p * scale + offset. Measurements stay in the caller's (unscaled)
// units, so layout code is unaware of the zoom; text is drawn scaled.

#include "drugie/ui/Renderer.hpp"

namespace drugie::ui {

class TransformRenderer final : public Renderer {
public:
    TransformRenderer(Renderer& base, Vec2 offset, float scale) : base_(base), offset_(offset), scale_(scale) {}

    float scale() const { return scale_; }
    Vec2 map(Vec2 p) const { return {p.x * scale_ + offset_.x, p.y * scale_ + offset_.y}; }
    Rect map(const Rect& r) const { return {r.x * scale_ + offset_.x, r.y * scale_ + offset_.y, r.w * scale_, r.h * scale_}; }
    Vec2 unmap(Vec2 p) const { return {(p.x - offset_.x) / scale_, (p.y - offset_.y) / scale_}; }

    void clear(Color color) override { base_.clear(color); }
    void fillRect(const Rect& rect, Color color) override { base_.fillRect(map(rect), color); }
    void fillRoundedRect(const Rect& rect, float radius, Color color) override {
        base_.fillRoundedRect(map(rect), radius * scale_, color);
    }
    void drawLine(Vec2 a, Vec2 b, float width, Color color) override {
        base_.drawLine(map(a), map(b), width * scale_, color);
    }
    void drawText(std::string_view text, Vec2 topLeft, TextStyle style, Color color) override {
        base_.drawTextScaled(text, map(topLeft), style, color, scale_);
    }
    void drawTextScaled(std::string_view text, Vec2 topLeft, TextStyle style, Color color, float scale) override {
        base_.drawTextScaled(text, map(topLeft), style, color, scale * scale_);
    }
    Vec2 measureText(std::string_view text, TextStyle style) override { return base_.measureText(text, style); }
    float lineHeight(TextStyle style) override { return base_.lineHeight(style); }
    void pushClip(const Rect& rect) override { base_.pushClip(map(rect)); }
    void popClip() override { base_.popClip(); }

private:
    Renderer& base_;
    Vec2 offset_;
    float scale_;
};

}  // namespace drugie::ui
