#include "drugie/app/Widgets.hpp"

#include "drugie/app/Theme.hpp"

namespace drugie::app::widgets {

void checkbox(ui::Renderer& r, const ui::Rect& box, bool checked, ui::Color accent) {
    const float radius = box.w / 2;
    if (checked) {
        r.fillRoundedRect(box, radius, accent);
        const float w = box.w, h = box.h;
        const ui::Vec2 a{box.x + 0.27f * w, box.y + 0.52f * h};
        const ui::Vec2 b{box.x + 0.44f * w, box.y + 0.69f * h};
        const ui::Vec2 c{box.x + 0.75f * w, box.y + 0.34f * h};
        r.drawLine(a, b, 2.5f, theme::kSurface);
        r.drawLine(b, c, 2.5f, theme::kSurface);
    } else {
        r.fillRoundedRect(box, radius, theme::kDivider);
        r.fillRoundedRect(box.inset(2.f), radius - 2.f, theme::kSurface);
    }
}

void chevronLeft(ui::Renderer& r, ui::Vec2 c, ui::Color color) {
    r.drawLine({c.x + 4.f, c.y - 8.f}, {c.x - 4.f, c.y}, 2.5f, color);
    r.drawLine({c.x - 4.f, c.y}, {c.x + 4.f, c.y + 8.f}, 2.5f, color);
}

void arrow(ui::Renderer& r, ui::Vec2 c, bool right, ui::Color color) {
    const float d = right ? 1.f : -1.f;
    r.drawLine({c.x - 7.f * d, c.y}, {c.x + 7.f * d, c.y}, 2.f, color);
    r.drawLine({c.x + 7.f * d, c.y}, {c.x + 2.f * d, c.y - 5.f}, 2.f, color);
    r.drawLine({c.x + 7.f * d, c.y}, {c.x + 2.f * d, c.y + 5.f}, 2.f, color);
}

void centeredText(ui::Renderer& r, const ui::Rect& rect, std::string_view text, ui::TextStyle style,
                  ui::Color color) {
    const ui::Vec2 sz = r.measureText(text, style);
    r.drawText(text, {rect.center().x - sz.x / 2, rect.center().y - r.lineHeight(style) / 2}, style, color);
}

void button(ui::Renderer& r, const ui::Rect& rect, std::string_view label, bool primary) {
    r.fillRoundedRect(rect, rect.h / 2, primary ? theme::kAccent : theme::kSurfaceAlt);
    centeredText(r, rect, label, ui::TextStyle::BodyBold, primary ? theme::kSurface : theme::kText);
}

}  // namespace drugie::app::widgets
