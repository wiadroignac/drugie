#include "drugie/app/CanvasScreen.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "drugie/app/App.hpp"
#include "drugie/app/FractalLayout.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::Object;
using core::ObjectId;
using core::ObjectKind;
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
using ui::Vec2;
namespace th = theme;

namespace {
constexpr float kHeaderH = 46.f;
constexpr float kRowH = 40.f;
constexpr float kMoreH = 30.f;
constexpr float kAddH = 40.f;
constexpr std::size_t kMaxRows = 7;
constexpr float kCalCell = 28.f;
constexpr float kMapRadius = 118.f;  // disc the fractal preview is fitted into
constexpr float kMapMargin = 10.f;   // empty space kept around the branches
constexpr float kNoteMaxLines = 7.f;

std::vector<ui::TextRun> bodyRuns(const core::Document& doc, const std::string& body) {
    std::vector<ui::TextRun> runs;
    for (const core::TextSegment& seg : core::splitLinks(body)) {
        if (!seg.link) {
            runs.push_back({seg.text, th::kText});
        } else if (const Object* t = doc.find(*seg.link)) {
            runs.push_back({widgets::titleOf(*t), th::kLink, -1, true});
        } else {
            runs.push_back({seg.text.empty() ? "usunięty obiekt" : seg.text, th::kTextMuted});
        }
    }
    return runs;
}

// A mind map on the canvas has no card: its shape is the fractal itself, and
// its footprint (used for padding and touching) is the box around the drawn
// branches and the title under them.
struct MapShape {
    std::vector<fractal::Node> nodes;  // positions relative to the footprint's top-left
    Vec2 size;
    std::string label;
    Rect labelRect;  // relative to the footprint's top-left
};

MapShape mapShape(ui::Renderer& r, const core::Document& doc, const Object& o) {
    MapShape s;
    s.nodes = fractal::layout(doc, o.id, {0.f, 0.f}, kMapRadius, 1.f);
    fractal::fit(s.nodes, {0.f, 0.f}, kMapRadius);
    float x0 = 0.f, y0 = 0.f, x1 = 0.f, y1 = 0.f;
    for (const fractal::Node& n : s.nodes) {
        const float rad = std::max(1.5f, n.radius);
        x0 = std::min(x0, n.pos.x - rad);
        y0 = std::min(y0, n.pos.y - rad);
        x1 = std::max(x1, n.pos.x + rad);
        y1 = std::max(y1, n.pos.y + rad);
    }
    // The title sits under the branches, centred below the centre node.
    s.label = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, th::kWidgetWidth - 2 * kMapMargin);
    const Vec2 ls = r.measureText(s.label, TextStyle::BodyBold);
    s.labelRect = {-ls.x / 2 - 8.f, y1 + 4.f, ls.x + 16.f, ls.y + 4.f};
    if (fractal::branches(doc, o.id).empty()) s.labelRect.h += r.lineHeight(TextStyle::Caption) + 2.f;  // hint
    x0 = std::min(x0, s.labelRect.x);
    x1 = std::max(x1, s.labelRect.right());
    y1 = std::max(y1, s.labelRect.bottom());
    const Vec2 shift{kMapMargin - x0, kMapMargin - y0};
    for (fractal::Node& n : s.nodes) n.pos = n.pos + shift;
    s.labelRect = s.labelRect.translated(shift.x, shift.y);
    s.size = {std::ceil(x1 - x0 + 2 * kMapMargin), std::ceil(y1 - y0 + 2 * kMapMargin)};
    return s;
}
}  // namespace

// ---- layout ------------------------------------------------------------------------------

Vec2 CanvasScreen::widgetSize(ui::Renderer& r, const Object& o) {
    const float w = th::kWidgetWidth;
    switch (o.kind) {
        case ObjectKind::TaskList: {
            const std::size_t n = app_.doc().children(o.id).size();
            const float rows = static_cast<float>(std::min(n, kMaxRows));
            return {w, kHeaderH + rows * kRowH + (n > kMaxRows ? kMoreH : 0.f) + kAddH + 8.f};
        }
        case ObjectKind::Calendar: {
            const core::LocalDate d = core::localDate(app_.doc().now());
            const int weeks = (core::weekdayMondayFirst(d.year, d.month, 1) + core::daysInMonth(d.year, d.month) + 6) / 7;
            return {w, kHeaderH + 20.f + static_cast<float>(weeks) * kCalCell + 10.f};
        }
        case ObjectKind::MindMap: return mapShape(r, app_.doc(), o).size;
        case ObjectKind::Note: {
            const float lh = r.lineHeight(TextStyle::Body);
            float textH = lh;
            if (!o.body.empty()) {
                auto block = ui::layoutRuns(r, bodyRuns(app_.doc(), o.body), TextStyle::Body, w - 28.f);
                textH = std::min(block.height, kNoteMaxLines * lh);
            }
            return {w, std::max(96.f, kHeaderH + textH + 16.f)};
        }
        default: return {w, 96.f};
    }
}

void CanvasScreen::layoutWidgets(ui::Renderer& r) {
    const auto kids = app_.doc().children(id_);
    items_.clear();
    std::vector<std::size_t> unplaced;
    for (const Object* k : kids) {
        const Vec2 size = widgetSize(r, *k);
        Rect rect{0.f, 0.f, size.x, size.y};
        if (k->position) {
            rect.x = k->position->x;
            rect.y = k->position->y;
        } else {
            unplaced.push_back(items_.size());
        }
        items_.push_back({k->id, rect});
    }
    if (!unplaced.empty()) {
        const float rowWidth = std::max(content_.w - 2 * th::kPad, 2 * th::kWidgetWidth + canvas::kGap);
        std::vector<canvas::Item> placed;
        for (std::size_t i = 0; i < items_.size(); ++i) {
            if (std::find(unplaced.begin(), unplaced.end(), i) == unplaced.end()) placed.push_back(items_[i]);
        }
        for (std::size_t i : unplaced) {
            const Vec2 p = canvas::placeNew(placed, {items_[i].rect.w, items_[i].rect.h}, rowWidth);
            items_[i].rect.x = p.x;
            items_[i].rect.y = p.y;
            placed.push_back(items_[i]);
        }
    }
    canvas::normalize(items_);
    if (!widgetDrag_ && !taskDrag_) persist(items_);
}

void CanvasScreen::persist(const std::vector<canvas::Item>& items) {
    core::Document& doc = app_.doc();
    for (const canvas::Item& it : items) {
        const Object* o = doc.find(it.id);
        if (!o) continue;
        const core::Position p{std::round(it.rect.x), std::round(it.rect.y)};
        if (!o->position || std::fabs(o->position->x - p.x) > 0.5f || std::fabs(o->position->y - p.y) > 0.5f)
            (void)doc.setPosition(it.id, p);
    }
}

void CanvasScreen::clampCamera(float slack) {
    const Rect b = canvas::bounds(items_);
    const float vw = content_.w - 2 * th::kPad;
    const float vh = content_.h - 2 * th::kPad - th::kFabSize - th::kPad;
    camera_.x = std::clamp(camera_.x, b.x - slack, std::max(b.x, b.right() - vw) + slack);
    camera_.y = std::clamp(camera_.y, b.y - slack, std::max(b.y, b.bottom() - vh) + slack);
}

// ---- rendering ---------------------------------------------------------------------------

void CanvasScreen::addHit(Hit::Kind kind, const Rect& rect, ObjectId id, ObjectId widget) {
    const Rect visible = rect.intersection(content_);
    if (visible.w > 0 && visible.h > 0) hits_.push_back({kind, visible, std::move(id), std::move(widget)});
}

std::optional<CanvasScreen::Hit> CanvasScreen::hitTest(Vec2 p) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rect.contains(p)) return *it;
    }
    return std::nullopt;
}

void CanvasScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    safe_ = safe;
    hits_.clear();
    taskSlots_.clear();
    listAreas_.clear();
    daySlots_.clear();
    r.clear(th::kBackground);
    const Object* self = app_.doc().find(id_);
    if (!self) return;

    const float top = viewport.y + safe.top + th::kTopBarHeight;
    content_ = {viewport.x + safe.left, top, viewport.w - safe.left - safe.right, viewport.bottom() - top};
    origin_ = {content_.x + th::kPad, content_.y + th::kPad};
    layoutWidgets(r);
    if (!cameraReady_) {
        const Rect b = canvas::bounds(items_);
        camera_ = {b.x, b.y};
        cameraReady_ = true;
    }
    if (!widgetDrag_ && !taskDrag_) clampCamera();

    r.pushClip(content_);
    // Dotted canvas background, moving with the camera.
    constexpr float kDot = 32.f;
    const float ox = std::fmod(origin_.x - camera_.x, kDot), oy = std::fmod(origin_.y - camera_.y, kDot);
    for (float y = content_.y + oy - kDot; y < content_.bottom(); y += kDot)
        for (float x = content_.x + ox - kDot; x < content_.right(); x += kDot)
            r.fillRect({x - 1.f, y - 1.f, 2.f, 2.f}, th::kDivider);

    if (items_.empty()) {
        const float w = content_.w - 2 * th::kPad;
        auto block = ui::layoutRuns(r,
                                    {{"Pusta kanwa. Dotknij +, aby dodać listę, kalendarz, mapę myśli albo notatkę. "
                                      "Przytrzymaj element, aby go przesunąć.",
                                      th::kTextMuted}},
                                    TextStyle::Body, w - 32.f);
        const Rect card{origin_.x, origin_.y, w, block.height + 32.f};
        r.fillRoundedRect(card, th::kRadius, th::kSurfaceAlt);
        ui::drawTextBlock(r, block, {card.x + 16.f, card.y + 16.f}, TextStyle::Body);
    }

    const std::vector<canvas::Item>& shown = widgetDrag_ ? widgetDrag_->preview : items_;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const Object* o = app_.doc().find(shown[i].id);
        if (!o) continue;
        const Rect sr = toScreen(shown[i].rect);
        if (widgetDrag_ && i == widgetDrag_->index) {
            // Where the widget will land (a mind map shows a faint copy of itself).
            if (o->kind == ObjectKind::MindMap) {
                drawMindMap(r, *o, sr, MapLook::Ghost);
            } else {
                r.fillRoundedRect(sr, th::kRadius, th::kAccent.withAlpha(36));
                r.fillRoundedRect(sr.inset(2.f), th::kRadius - 2.f, th::kBackground.withAlpha(200));
            }
            continue;
        }
        if (sr.right() < content_.x || sr.x > content_.right() || sr.bottom() < content_.y || sr.y > content_.bottom())
            continue;
        drawWidget(r, *o, sr, !widgetDrag_, false);
    }
    if (widgetDrag_) {
        if (const Object* o = app_.doc().find(widgetDrag_->id)) {
            const Rect& c = widgetDrag_->preview[widgetDrag_->index].rect;
            const Vec2 p = widgetDrag_->finger - widgetDrag_->grab;
            drawWidget(r, *o, {p.x, p.y, c.w, c.h}, false, true);
        }
    }
    if (taskDrag_) {
        if (taskDrag_->targetList.size() && !taskDrag_->overDelete) {
            // Insertion marker in the target list.
            float y = -1.f;
            std::size_t k = 0;
            Rect area{};
            for (const ListArea& la : listAreas_)
                if (la.list == taskDrag_->targetList) area = la.rect;
            for (const TaskSlot& s : taskSlots_) {
                if (s.list != taskDrag_->targetList || s.task == taskDrag_->task) continue;
                if (k == taskDrag_->targetIndex) y = s.rect.y;
                ++k;
                if (k == taskDrag_->targetIndex) y = s.rect.bottom();
            }
            if (y < 0.f) y = area.y + kHeaderH;
            r.fillRoundedRect({area.x + 10.f, y - 2.f, area.w - 20.f, 4.f}, 2.f, th::kAccent);
        }
        if (const Object* t = app_.doc().find(taskDrag_->task)) {
            const Vec2 p = taskDrag_->finger - taskDrag_->grab;
            drawTaskRow(r, *t, {p.x, p.y, taskDrag_->size.x, taskDrag_->size.y}, true);
        }
    }
    r.popClip();

    const Rect back = widgets::topBar(r, app_.doc(), id_, viewport, safe, app_.canGoBack(), 48.f);
    if (back.w > 0) hits_.push_back({Hit::Kind::Back, back, {}, {}});
    const Rect info{viewport.right() - safe.right - 52.f, viewport.y + safe.top + 6.f, 44.f, 44.f};
    widgets::infoButton(r, info);
    hits_.push_back({Hit::Kind::Info, info, id_, {}});

    if (widgetDrag_ || taskDrag_) {
        deleteZone_ = {viewport.x, viewport.y, viewport.w, top - viewport.y};
        const bool active = widgetDrag_ ? widgetDrag_->overDelete : taskDrag_->overDelete;
        widgets::deleteZone(r, deleteZone_, viewport.y + safe.top + th::kTopBarHeight / 2, active);
    } else {
        hits_.push_back({Hit::Kind::Fab, widgets::fab(r, viewport, safe), id_, {}});
    }
}

void CanvasScreen::drawWidget(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive, bool lifted) {
    if (o.kind == ObjectKind::MindMap) {  // no card: drawn straight on the canvas
        if (interactive) addHit(Hit::Kind::Open, rect, o.id, o.id);
        drawMindMap(r, o, rect, lifted ? MapLook::Lifted : MapLook::Normal);
        return;
    }
    if (lifted) r.fillRoundedRect(rect.translated(0, 8).inset(-3.f), th::kRadius + 3.f, th::kShadow.withAlpha(70));
    else r.fillRoundedRect(rect.translated(0, 2), th::kRadius, th::kShadow);
    r.fillRoundedRect(rect, th::kRadius, th::kSurface);
    if (interactive) addHit(Hit::Kind::Open, rect, o.id, o.id);
    switch (o.kind) {
        case ObjectKind::TaskList: drawList(r, o, rect, interactive); break;
        case ObjectKind::Calendar: drawCalendar(r, o, rect, interactive); break;
        case ObjectKind::Note: drawNote(r, o, rect); break;
        default: drawHeader(r, o, rect, {}); break;
    }
}

void CanvasScreen::drawHeader(ui::Renderer& r, const Object& o, const Rect& rect, std::string_view trailing) {
    const ui::Color kc = th::kindColor(o.kind);
    const Vec2 gc{rect.x + 23.f, rect.y + kHeaderH / 2};
    widgets::circle(r, gc, 11.f, kc);
    widgets::centeredText(r, {gc.x - 11.f, gc.y - 11.f, 22.f, 22.f}, th::kindGlyph(o.kind), TextStyle::Caption,
                          th::kSurface);
    const float tw = trailing.empty() ? 0.f : r.measureText(trailing, TextStyle::Caption).x + 8.f;
    const float tx = rect.x + 42.f;
    const std::string title = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, rect.right() - 12.f - tw - tx);
    r.drawText(title, {tx, gc.y - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold, th::kText);
    if (!trailing.empty())
        r.drawText(trailing, {rect.right() - 12.f - tw + 8.f, gc.y - r.lineHeight(TextStyle::Caption) / 2},
                   TextStyle::Caption, th::kTextMuted);
}

void CanvasScreen::drawTaskRow(ui::Renderer& r, const Object& t, const Rect& row, bool lifted) {
    if (lifted) {
        r.fillRoundedRect(row.translated(0, 6).inset(-2.f), 10.f, th::kShadow.withAlpha(70));
        r.fillRoundedRect(row, 10.f, th::kSurface);
    }
    const Rect box{row.x + 12.f, row.center().y - 10.f, 20.f, 20.f};
    widgets::checkbox(r, box, t.done, th::kindColor(ObjectKind::Task));
    const float tx = box.right() + 10.f;
    const std::string title = ui::ellipsize(r, widgets::titleOf(t), TextStyle::Body, row.right() - 10.f - tx);
    const float lh = r.lineHeight(TextStyle::Body);
    const float ty = row.center().y - lh / 2;
    r.drawText(title, {tx, ty}, TextStyle::Body, t.done ? th::kTextMuted : th::kText);
    if (t.done) r.fillRect({tx, ty + lh * 0.55f, r.measureText(title, TextStyle::Body).x, 1.5f}, th::kTextMuted);
}

void CanvasScreen::drawList(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    const auto tasks = app_.doc().children(o.id);
    drawHeader(r, o, rect, std::to_string(tasks.size()));
    listAreas_.push_back({o.id, rect});
    float y = rect.y + kHeaderH;
    const std::size_t shown = std::min(tasks.size(), kMaxRows);
    for (std::size_t i = 0; i < shown; ++i) {
        const Object& t = *tasks[i];
        const Rect row{rect.x + 6.f, y, rect.w - 12.f, kRowH};
        r.fillRect({row.x + 8.f, row.y, row.w - 16.f, 1.f}, th::kDivider);
        const bool dragged = taskDrag_ && taskDrag_->task == t.id;
        if (dragged) r.fillRoundedRect(row.inset(2.f), 8.f, th::kSurfaceAlt);
        else drawTaskRow(r, t, row, false);
        taskSlots_.push_back({t.id, o.id, row});
        if (interactive) {
            addHit(Hit::Kind::TaskRow, row, t.id, o.id);
            addHit(Hit::Kind::TaskDone, {row.x, row.y, 44.f, row.h}, t.id, o.id);
        }
        y += kRowH;
    }
    if (tasks.size() > kMaxRows) {
        const std::string more = "+ jeszcze " + std::to_string(tasks.size() - kMaxRows);
        r.drawText(more, {rect.x + 18.f, y + (kMoreH - r.lineHeight(TextStyle::Caption)) / 2}, TextStyle::Caption,
                   th::kTextMuted);
        y += kMoreH;
    }
    const Rect add{rect.x + 6.f, y, rect.w - 12.f, kAddH};
    r.fillRoundedRect(add.inset(2.f, 4.f), 8.f, th::kSurfaceAlt.withAlpha(140));
    r.drawText("+  Dodaj zadanie", {add.x + 12.f, add.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body,
               th::kAccent);
    if (interactive) addHit(Hit::Kind::AddTask, add, o.id, o.id);
}

void CanvasScreen::drawCalendar(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    (void)interactive;
    const core::LocalDate today = core::localDate(app_.doc().now());
    const int year = today.year, month = today.month;
    const std::string label = std::string(th::monthName(month)) + " " + std::to_string(year);
    drawHeader(r, o, rect, label);

    std::set<int> eventDays;
    for (const Object* t : app_.doc().children(o.id)) {
        if (!t->schedule) continue;
        const core::LocalDate d = core::localDate(t->schedule->startMs);
        if (d.year == year && d.month == month) eventDays.insert(d.day);
    }
    const float cw = (rect.w - 20.f) / 7.f;
    const float x0 = rect.x + 10.f;
    float y = rect.y + kHeaderH;
    const float capH = r.lineHeight(TextStyle::Caption);
    for (int i = 0; i < 7; ++i) {
        const std::string_view wd = th::weekdayShort(i);
        const float w = r.measureText(wd, TextStyle::Caption).x * 0.85f;
        r.drawTextScaled(wd, {x0 + cw * static_cast<float>(i) + (cw - w) / 2, y + 2.f}, TextStyle::Caption,
                         i >= 5 ? th::kDanger.withAlpha(170) : th::kTextMuted, 0.85f);
    }
    y += 20.f;
    const int first = core::weekdayMondayFirst(year, month, 1);
    const int days = core::daysInMonth(year, month);
    const ui::Color cc = th::kindColor(ObjectKind::Calendar);
    for (int d = 1; d <= days; ++d) {
        const int cell = first + d - 1;
        const Rect c{x0 + cw * static_cast<float>(cell % 7), y + kCalCell * static_cast<float>(cell / 7), cw, kCalCell};
        const std::string num = std::to_string(d);
        const float nw = r.measureText(num, TextStyle::Caption).x;
        const bool isToday = d == today.day;
        if (isToday) widgets::circle(r, {c.center().x, c.center().y - 2.f}, 11.f, th::kAccent);
        r.drawText(num, {c.center().x - nw / 2, c.center().y - 2.f - capH / 2}, TextStyle::Caption,
                   isToday ? th::kSurface : th::kText);
        if (eventDays.count(d)) widgets::circle(r, {c.center().x, c.bottom() - 3.f}, 2.5f, cc);
        daySlots_.push_back({o.id, core::localTime(year, month, d), c});
    }
}

void CanvasScreen::drawMindMap(ui::Renderer& r, const Object& o, const Rect& rect, MapLook look) {
    MapShape s = mapShape(r, app_.doc(), o);
    if (s.nodes.empty()) return;
    const Vec2 off{rect.x, rect.y};
    for (fractal::Node& n : s.nodes) n.pos = n.pos + off;
    const Rect label = s.labelRect.translated(off.x, off.y);
    const bool ghost = look == MapLook::Ghost;
    const auto tint = [&](ui::Color c) { return ghost ? c.withAlpha(60) : c; };
    const ui::Color nc = th::kindColor(ObjectKind::MindNode);
    const auto radius = [](const fractal::Node& n) { return std::max(1.5f, n.radius); };

    if (look == MapLook::Lifted) {  // soft shadow under every node while carried
        for (const fractal::Node& n : s.nodes)
            widgets::circle(r, n.pos + Vec2{0.f, 6.f}, radius(n) + 2.f, th::kShadow.withAlpha(60));
    }
    for (std::size_t i = 1; i < s.nodes.size(); ++i) {
        const auto& n = s.nodes[i];
        const auto& p = s.nodes[static_cast<std::size_t>(n.parent)];
        r.drawLine(p.pos, n.pos, std::clamp(n.bound * 0.05f, 1.f, 3.f), tint(nc.withAlpha(150)));
    }
    for (std::size_t i = 1; i < s.nodes.size(); ++i) widgets::circle(r, s.nodes[i].pos, radius(s.nodes[i]), tint(nc));
    widgets::circle(r, s.nodes[0].pos, s.nodes[0].radius, tint(th::kindColor(ObjectKind::MindMap)));

    // Title on a background-coloured patch: hides the dots, shows no edge.
    const float lh = r.lineHeight(TextStyle::BodyBold);
    if (!ghost) r.fillRoundedRect(label, 10.f, th::kBackground);
    r.drawText(s.label, {label.x + 8.f, label.y + 2.f}, TextStyle::BodyBold, tint(th::kText));
    if (fractal::branches(app_.doc(), o.id).empty()) {
        const std::string_view hint = "Dotknij, aby dodać myśli";
        const Vec2 sz = r.measureText(hint, TextStyle::Caption);
        r.drawText(hint, {label.center().x - sz.x / 2, label.y + 2.f + lh + 2.f}, TextStyle::Caption,
                   tint(th::kTextMuted));
    }
}

void CanvasScreen::drawNote(ui::Renderer& r, const Object& o, const Rect& rect) {
    drawHeader(r, o, rect, {});
    const float lh = r.lineHeight(TextStyle::Body);
    const Rect text{rect.x + 14.f, rect.y + kHeaderH, rect.w - 28.f, rect.h - kHeaderH - 12.f};
    if (o.body.empty()) {
        r.drawText("Pusta notatka", {text.x, text.y}, TextStyle::Body, th::kTextMuted);
        return;
    }
    auto block = ui::layoutRuns(r, bodyRuns(app_.doc(), o.body), TextStyle::Body, text.w);
    r.pushClip({text.x - 2.f, text.y, text.w + 4.f, std::min(text.h, kNoteMaxLines * lh)});
    ui::drawTextBlock(r, block, {text.x, text.y}, TextStyle::Body);
    r.popClip();
}

// ---- interaction -------------------------------------------------------------------------

bool CanvasScreen::isAnimating() const {
    return widgetDrag_.has_value() || taskDrag_.has_value() || std::hypot(velocity_.x, velocity_.y) > 5.f;
}

bool CanvasScreen::cancelDrag() {
    const bool had = widgetDrag_ || taskDrag_;
    widgetDrag_.reset();
    taskDrag_.reset();
    return had;
}

void CanvasScreen::updateDrag() {
    if (widgetDrag_) {
        WidgetDrag& d = *widgetDrag_;
        d.overDelete = deleteZone_.contains(d.finger);
        const Vec2 wanted = toCanvas(d.finger - d.grab);
        d.preview = items_;
        if (d.index < d.preview.size()) {
            d.preview[d.index].rect.x = wanted.x;
            d.preview[d.index].rect.y = wanted.y;
            canvas::drop(d.preview, d.index, wanted);
        }
    }
    if (taskDrag_) {
        TaskDrag& d = *taskDrag_;
        d.overDelete = deleteZone_.contains(d.finger);
        d.targetList.clear();
        d.targetCalendar.clear();
        if (d.overDelete) return;
        for (const ListArea& la : listAreas_) {
            if (!la.rect.contains(d.finger)) continue;
            d.targetList = la.list;
            d.targetIndex = 0;
            for (const TaskSlot& s : taskSlots_) {
                if (s.list == la.list && s.task != d.task && s.rect.center().y < d.finger.y) ++d.targetIndex;
            }
            return;
        }
        for (const DaySlot& ds : daySlots_) {
            if (ds.rect.contains(d.finger)) {
                d.targetCalendar = ds.calendar;
                d.targetDay = ds.day;
                return;
            }
        }
    }
}

void CanvasScreen::finishWidgetDrag(const WidgetDrag& d) {
    if (d.overDelete) {
        app_.removeObject(d.id);
        return;
    }
    persist(d.preview);
}

void CanvasScreen::finishTaskDrag(const TaskDrag& d) {
    core::Document& doc = app_.doc();
    if (d.overDelete) {
        app_.removeObject(d.task);
        return;
    }
    if (!d.targetList.empty()) {
        if (d.targetList == d.fromList) (void)doc.reorder(d.task, d.targetIndex);
        else if (auto s = doc.move(d.task, d.targetList, d.targetIndex); !s) app_.showMessage(s.error().message);
        return;
    }
    if (!d.targetCalendar.empty()) {
        const Object* t = doc.find(d.task);
        if (!t) return;
        if (t->parent != d.targetCalendar) {
            if (auto s = doc.move(d.task, d.targetCalendar, doc.children(d.targetCalendar).size()); !s) {
                app_.showMessage(s.error().message);
                return;
            }
            t = doc.find(d.task);
        }
        core::TimeMs timeOfDay = 9 * core::kHourMs, duration = core::kHourMs;
        if (t && t->schedule) {
            timeOfDay = t->schedule->startMs - core::startOfLocalDay(t->schedule->startMs);
            duration = t->schedule->endMs - t->schedule->startMs;
        }
        const core::TimeMs start = d.targetDay + timeOfDay;
        (void)doc.setSchedule(d.task, core::Schedule{start, start + duration, false});
        const core::LocalDate ld = core::localDate(start);
        app_.showMessage("Zaplanowano na " + std::to_string(ld.day) + " " + std::string(th::monthGenitive(ld.month)));
    }
}

void CanvasScreen::onGesture(const Gesture& g) {
    core::Document& doc = app_.doc();
    switch (g.type) {
        case Gesture::Type::Tap: {
            auto hit = hitTest(g.pos);
            if (!hit) return;
            switch (hit->kind) {
                case Hit::Kind::Back: app_.back(); break;
                case Hit::Kind::Info: app_.openDetails(id_); break;
                case Hit::Kind::Fab: app_.beginCreate(id_); break;
                case Hit::Kind::Open:
                case Hit::Kind::TaskRow: app_.navigateTo(hit->id); break;
                case Hit::Kind::TaskDone:
                    if (const Object* t = doc.find(hit->id)) (void)doc.setDone(hit->id, !t->done);
                    break;
                case Hit::Kind::AddTask: app_.createAndName(hit->id, ObjectKind::Task); break;
            }
            break;
        }
        case Gesture::Type::LongPress: {
            auto hit = hitTest(g.pos);
            if (!hit || hit->widget.empty()) return;
            velocity_ = {};
            if (hit->kind == Hit::Kind::TaskRow || hit->kind == Hit::Kind::TaskDone) {
                for (const TaskSlot& s : taskSlots_) {
                    if (s.task != hit->id) continue;
                    TaskDrag d;
                    d.task = s.task;
                    d.fromList = s.list;
                    d.grab = g.pos - Vec2{s.rect.x, s.rect.y};
                    d.finger = d.start = g.pos;
                    d.size = {s.rect.w, s.rect.h};
                    taskDrag_ = d;
                    updateDrag();
                    return;
                }
                return;
            }
            for (std::size_t i = 0; i < items_.size(); ++i) {
                if (items_[i].id != hit->widget) continue;
                WidgetDrag d;
                d.index = i;
                d.id = items_[i].id;
                const Rect sr = toScreen(items_[i].rect);
                d.grab = g.pos - Vec2{sr.x, sr.y};
                d.finger = d.start = g.pos;
                widgetDrag_ = d;
                updateDrag();
                return;
            }
            break;
        }
        case Gesture::Type::Drag: {
            auto track = [&](Vec2& finger, Vec2 start, bool& moved) {
                finger = g.pos;
                if (std::hypot(g.pos.x - start.x, g.pos.y - start.y) > 24.f) moved = true;
            };
            if (widgetDrag_) track(widgetDrag_->finger, widgetDrag_->start, widgetDrag_->moved);
            if (taskDrag_) track(taskDrag_->finger, taskDrag_->start, taskDrag_->moved);
            updateDrag();
            break;
        }
        case Gesture::Type::DragEnd:
            if (widgetDrag_) {
                widgetDrag_->finger = g.pos;
                updateDrag();
                const WidgetDrag d = *widgetDrag_;
                widgetDrag_.reset();
                finishWidgetDrag(d);
            }
            if (taskDrag_) {
                taskDrag_->finger = g.pos;
                updateDrag();
                const TaskDrag d = *taskDrag_;
                taskDrag_.reset();
                finishTaskDrag(d);
            }
            break;
        case Gesture::Type::Pan:
            if (!widgetDrag_ && !taskDrag_) {
                camera_ = camera_ - g.delta;
                velocity_ = {};
                clampCamera();
            }
            break;
        case Gesture::Type::PanEnd: velocity_ = g.velocity * -1.f; break;
        case Gesture::Type::Cancel: cancelDrag(); break;
    }
}

void CanvasScreen::onScroll(const ui::ScrollEvent& e) {
    camera_.y -= e.dy;
    clampCamera();
}

void CanvasScreen::update(float dt) {
    if (std::hypot(velocity_.x, velocity_.y) > 5.f) {
        camera_ = camera_ + velocity_ * dt;
        const Vec2 before = camera_;
        clampCamera();
        if (before.x != camera_.x) velocity_.x = 0.f;
        if (before.y != camera_.y) velocity_.y = 0.f;
        velocity_ = velocity_ * std::pow(0.05f, dt);
    } else {
        velocity_ = {};
    }
    const bool moved = widgetDrag_ ? widgetDrag_->moved : (taskDrag_ && taskDrag_->moved);
    if (moved) {
        // Pan the canvas when dragging near an edge (only after the finger has
        // really moved, so pressing a card near the edge does not scroll).
        const Vec2 f = widgetDrag_ ? widgetDrag_->finger : taskDrag_->finger;
        const float edge = 36.f, speed = 600.f * dt;
        Vec2 d{};
        if (f.x < content_.x + edge) d.x = -speed;
        if (f.x > content_.right() - edge) d.x = speed;
        if (f.y > content_.y && f.y < content_.y + edge) d.y = -speed;
        if (f.y > content_.bottom() - edge) d.y = speed;
        if (d.x != 0.f || d.y != 0.f) {
            camera_ = camera_ + d;
            clampCamera(th::kWidgetWidth);
            updateDrag();
        }
    }
}

}  // namespace drugie::app
