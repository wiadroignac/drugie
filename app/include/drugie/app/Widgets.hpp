#pragma once
// Small reusable drawing helpers built only on ui::Renderer.

#include <string_view>

#include <string>

#include "drugie/core/Document.hpp"
#include "drugie/ui/Renderer.hpp"

namespace drugie::app::widgets {

void checkbox(ui::Renderer& r, const ui::Rect& box, bool checked, ui::Color accent);
void chevronLeft(ui::Renderer& r, ui::Vec2 center, ui::Color color);
// Short horizontal arrow pointing right (or left when !right).
void arrow(ui::Renderer& r, ui::Vec2 center, bool right, ui::Color color);
// Rounded button with centred label; returns its rect for hit testing.
void button(ui::Renderer& r, const ui::Rect& rect, std::string_view label, bool primary);
void centeredText(ui::Renderer& r, const ui::Rect& rect, std::string_view text, ui::TextStyle style, ui::Color color);
void circle(ui::Renderer& r, ui::Vec2 center, float radius, ui::Color color);
// Small "×" used for remove buttons.
void cross(ui::Renderer& r, ui::Vec2 center, float size, ui::Color color);

// Title, or the kind's default title when empty.
std::string titleOf(const core::Object& o);

// Per-object display settings with their defaults applied.
inline constexpr int kDefaultListRows = 7;
inline constexpr int kDefaultCalendarWeeks = 6;
inline int listRows(const core::Object& o) { return o.rowLimit > 0 ? o.rowLimit : kDefaultListRows; }
inline int calendarWeeks(const core::Object& o) { return o.weeks > 0 ? o.weeks : kDefaultCalendarWeeks; }

// Top bar of every screen: background, optional back chevron and the
// breadcrumb path of `id`, leaving `trailing` dp free on the right for
// screen-specific buttons. Returns the back button rect (empty if none).
ui::Rect topBar(ui::Renderer& r, const core::Document& doc, const core::ObjectId& id, const ui::Rect& viewport,
                const ui::Insets& safe, bool showBack, float trailing);
// Round "i" button (opens the details page).
void infoButton(ui::Renderer& r, const ui::Rect& rect);
// Floating "+" button in the bottom-right corner; returns its rect.
ui::Rect fab(ui::Renderer& r, const ui::Rect& viewport, const ui::Insets& safe);
// Bar shown over the top bar while dragging: a square in the left corner
// takes the item out of the open element (one level up), the rest of the
// bar is the trash.
enum class DropZone { None, PullOut, Trash };
struct DragBar {
    ui::Rect pullOut;  // hit area: the whole left column of the bar
    ui::Rect trash;
    bool canPullOut = false;
    DropZone at(ui::Vec2 p) const {
        if (pullOut.contains(p)) return canPullOut ? DropZone::PullOut : DropZone::None;
        return trash.contains(p) ? DropZone::Trash : DropZone::None;
    }
};
// `zone` spans from the top of the screen to the bottom of the top bar.
// `pullOutLabel` (e.g. „Wyjmij do: Dom”) is shown while the square is hovered.
// The cursor of a dragged element: a coloured dot beyond its shorter edge
// nearest to where it was pressed, at the apex of the right isosceles triangle
// whose hypotenuse is that edge (half the edge's length away from it). Drops
// aim with the dot, so the element under the finger does not hide the target.
enum class DotSide { Left, Right, Top, Bottom };
DotSide dragDotSide(const ui::Rect& element, ui::Vec2 press);
ui::Vec2 dragDotOffset(ui::Vec2 size, DotSide side);  // from the element's top-left
void drawDragDot(ui::Renderer& r, ui::Vec2 pos, float radius = 7.f);

DragBar dragBar(ui::Renderer& r, const ui::Rect& zone, const ui::Insets& safe, DropZone active, bool canPullOut,
                std::string_view pullOutLabel);

}  // namespace drugie::app::widgets
