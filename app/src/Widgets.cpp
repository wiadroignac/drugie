#include "drugie/app/Widgets.hpp"

#include "drugie/app/Theme.hpp"
#include "drugie/ui/TextLayout.hpp"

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

void circle(ui::Renderer& r, ui::Vec2 c, float radius, ui::Color color) {
    r.fillRoundedRect({c.x - radius, c.y - radius, 2 * radius, 2 * radius}, radius, color);
}

void cross(ui::Renderer& r, ui::Vec2 c, float s, ui::Color color) {
    r.drawLine({c.x - s, c.y - s}, {c.x + s, c.y + s}, 2.f, color);
    r.drawLine({c.x - s, c.y + s}, {c.x + s, c.y - s}, 2.f, color);
}

std::string titleOf(const core::Object& o) {
    return o.title.empty() ? std::string(theme::defaultTitle(o.kind)) : o.title;
}

ui::Rect topBar(ui::Renderer& r, const core::Document& doc, const core::ObjectId& id, const ui::Rect& vp,
                const ui::Insets& safe, bool showBack, float trailing) {
    const float barBottom = vp.y + safe.top + theme::kTopBarHeight;
    const ui::Rect bar{vp.x, vp.y, vp.w, barBottom - vp.y};
    r.fillRect(bar, theme::kSurface);
    r.fillRect({bar.x, bar.bottom() - 1.f, bar.w, 1.f}, theme::kDivider);
    const float cy = vp.y + safe.top + theme::kTopBarHeight / 2;
    float x = vp.x + safe.left + theme::kPad;
    ui::Rect back{};
    if (showBack) {
        back = {vp.x + safe.left + 4.f, cy - 22.f, 44.f, 44.f};
        chevronLeft(r, back.center(), theme::kText);
        x = back.right() + 4.f;
    }
    // Breadcrumb: as many trailing path segments as fit.
    std::vector<std::string> names;
    for (const core::ObjectId& pid : doc.pathTo(id)) {
        if (const core::Object* p = doc.find(pid)) names.push_back(titleOf(*p));
    }
    const float maxW = vp.right() - safe.right - theme::kPad - trailing - x;
    std::string crumb = names.empty() ? std::string() : names.back();
    for (std::size_t i = names.size() - 1; !names.empty() && i-- > 0;) {
        std::string candidate = names[i] + "  ›  " + crumb;
        if (r.measureText(candidate, ui::TextStyle::BodyBold).x > maxW) {
            crumb = "…  ›  " + crumb;
            break;
        }
        crumb = std::move(candidate);
    }
    crumb = ui::ellipsize(r, crumb, ui::TextStyle::BodyBold, maxW);
    r.drawText(crumb, {x, cy - r.lineHeight(ui::TextStyle::BodyBold) / 2}, ui::TextStyle::BodyBold, theme::kText);
    return back;
}

void infoButton(ui::Renderer& r, const ui::Rect& rect) {
    const ui::Vec2 c = rect.center();
    circle(r, c, 13.f, theme::kTextMuted);
    circle(r, c, 11.f, theme::kSurface);
    r.fillRect({c.x - 1.25f, c.y - 2.f, 2.5f, 8.f}, theme::kTextMuted);
    circle(r, {c.x, c.y - 6.f}, 1.6f, theme::kTextMuted);
}

ui::Rect fab(ui::Renderer& r, const ui::Rect& vp, const ui::Insets& safe) {
    const ui::Rect f{vp.right() - safe.right - theme::kPad - theme::kFabSize,
                     vp.bottom() - safe.bottom - theme::kPad - theme::kFabSize, theme::kFabSize, theme::kFabSize};
    r.fillRoundedRect(f.translated(0, 3), theme::kFabSize / 2, theme::kShadow.withAlpha(50));
    r.fillRoundedRect(f, theme::kFabSize / 2, theme::kAccent);
    const ui::Vec2 c = f.center();
    r.drawLine({c.x - 11.f, c.y}, {c.x + 11.f, c.y}, 3.f, theme::kSurface);
    r.drawLine({c.x, c.y - 11.f}, {c.x, c.y + 11.f}, 3.f, theme::kSurface);
    return f;
}

DotSide dragDotSide(const ui::Rect& e, ui::Vec2 press) {
    if (e.w >= e.h) return press.x < e.center().x ? DotSide::Left : DotSide::Right;  // shorter: left/right
    return press.y < e.center().y ? DotSide::Top : DotSide::Bottom;
}

ui::Vec2 dragDotOffset(ui::Vec2 size, DotSide side) {
    switch (side) {
        case DotSide::Left: return {-size.y / 2, size.y / 2};
        case DotSide::Right: return {size.x + size.y / 2, size.y / 2};
        case DotSide::Top: return {size.x / 2, -size.x / 2};
        case DotSide::Bottom: return {size.x / 2, size.y + size.x / 2};
    }
    return {};
}

void drawDragDot(ui::Renderer& r, ui::Vec2 pos, float radius) {
    circle(r, pos + ui::Vec2{0.f, radius * 0.3f}, radius * 1.45f, theme::kShadow.withAlpha(80));
    circle(r, pos, radius * 1.3f, theme::kSurface);
    circle(r, pos, radius, theme::kAccent);
}

DragBar dragBar(ui::Renderer& r, const ui::Rect& zone, const ui::Insets& safe, DropZone active, bool canPullOut,
                std::string_view pullOutLabel) {
    const float side = theme::kTopBarHeight;
    DragBar bar;
    bar.canPullOut = canPullOut;
    bar.pullOut = {zone.x, zone.y, safe.left + side, zone.h};
    bar.trash = {bar.pullOut.right(), zone.y, zone.right() - bar.pullOut.right(), zone.h};
    const float cy = zone.bottom() - side / 2;
    // Drawn: a square in the bar's left corner (below the status bar); the rest is the trash.
    const ui::Rect square{zone.x, zone.bottom() - side, safe.left + side, side};

    // Trash: most of the bar (opaque: nothing of the top bar shows through).
    const bool trashOn = active == DropZone::Trash;
    r.fillRect(zone, theme::kSurface);
    r.fillRect({zone.x, zone.y, square.w, square.y - zone.y}, theme::kDanger.withAlpha(215));  // above the square
    r.fillRect(bar.trash, trashOn ? theme::kDanger : theme::kDanger.withAlpha(215));
    std::string msg = trashOn ? "Puść, aby usunąć" : "Upuść tutaj, aby usunąć";
    if (active == DropZone::PullOut && !pullOutLabel.empty()) msg = std::string(pullOutLabel);
    const float iconW = 18.f;
    const std::string shown = ui::ellipsize(r, msg, ui::TextStyle::BodyBold, bar.trash.w - iconW - 40.f);
    const ui::Vec2 sz = r.measureText(shown, ui::TextStyle::BodyBold);
    const float x0 = bar.trash.center().x - (sz.x + iconW + 10.f) / 2;
    if (active != DropZone::PullOut) {  // trash can
        const ui::Color c = theme::kSurface;
        r.fillRect({x0 + 1.f, cy - 7.f, 16.f, 2.f}, c);
        r.fillRect({x0 + 6.f, cy - 10.f, 6.f, 2.f}, c);
        r.fillRoundedRect({x0 + 3.f, cy - 4.f, 12.f, 13.f}, 2.f, c);
    }
    r.drawText(shown, {x0 + iconW + 10.f, cy - sz.y / 2}, ui::TextStyle::BodyBold, theme::kSurface);

    // Pull-out square in the left corner: an arrow up out of a box.
    const ui::Color bg = !canPullOut ? theme::kTextMuted.withAlpha(150)
                                     : (active == DropZone::PullOut ? theme::kAccent : theme::kAccent.withAlpha(200));
    r.fillRect(square, bg);
    r.fillRect({square.right() - 1.f, square.y, 1.f, square.h}, theme::kSurface.withAlpha(160));
    const ui::Vec2 c{zone.x + safe.left + side / 2, cy};
    const ui::Color fg = theme::kSurface.withAlpha(canPullOut ? 255 : 140);
    r.drawLine({c.x, c.y + 3.f}, {c.x, c.y - 12.f}, 2.5f, fg);
    r.drawLine({c.x - 6.f, c.y - 6.f}, {c.x, c.y - 12.f}, 2.5f, fg);
    r.drawLine({c.x + 6.f, c.y - 6.f}, {c.x, c.y - 12.f}, 2.5f, fg);
    r.drawLine({c.x - 10.f, c.y}, {c.x - 10.f, c.y + 10.f}, 2.f, fg);
    r.drawLine({c.x + 10.f, c.y}, {c.x + 10.f, c.y + 10.f}, 2.f, fg);
    r.drawLine({c.x - 10.f, c.y + 10.f}, {c.x + 10.f, c.y + 10.f}, 2.f, fg);
    return bar;
}

}  // namespace drugie::app::widgets
