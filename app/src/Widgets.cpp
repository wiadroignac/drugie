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

void deleteZone(ui::Renderer& r, const ui::Rect& zone, float cy, bool active) {
    r.fillRect(zone, active ? theme::kDanger : theme::kDanger.withAlpha(215));
    const std::string_view msg = active ? "Puść, aby usunąć" : "Upuść tutaj, aby usunąć";
    const ui::Vec2 sz = r.measureText(msg, ui::TextStyle::BodyBold);
    r.drawText(msg, {zone.center().x - sz.x / 2, cy - sz.y / 2}, ui::TextStyle::BodyBold, theme::kSurface);
}

}  // namespace drugie::app::widgets
