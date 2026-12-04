#pragma once
// Small reusable drawing helpers built only on ui::Renderer.

#include <string_view>

#include "drugie/ui/Renderer.hpp"

namespace drugie::app::widgets {

void checkbox(ui::Renderer& r, const ui::Rect& box, bool checked, ui::Color accent);
void chevronLeft(ui::Renderer& r, ui::Vec2 center, ui::Color color);
// Short horizontal arrow pointing right (or left when !right).
void arrow(ui::Renderer& r, ui::Vec2 center, bool right, ui::Color color);
// Rounded button with centred label; returns its rect for hit testing.
void button(ui::Renderer& r, const ui::Rect& rect, std::string_view label, bool primary);
void centeredText(ui::Renderer& r, const ui::Rect& rect, std::string_view text, ui::TextStyle style, ui::Color color);

}  // namespace drugie::app::widgets
