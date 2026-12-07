#include "drugie/app/CanvasScreen.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/TextLayout.hpp"
#include "drugie/ui/TransformRenderer.hpp"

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
constexpr float kAddH = 40.f;
constexpr float kCalCell = 28.f;
constexpr float kTaskCardH = 64.f;
constexpr float kMapRadius = 118.f;  // disc the fractal preview is fitted into
constexpr float kMapMargin = 10.f;   // empty space kept around the branches
constexpr float kNoteMaxLines = 7.f;
constexpr float kDescMaxLines = 12.f;
constexpr float kRelH = 36.f;
const ObjectId kStageId = "#stage";  // item of the pinned map (not an object)

// Labels of branches: on the pinned map they reach full size at a disc of
// kStageLabelRef on screen and show from half of it; on a map widget they
// appear only when zoomed in (detail beyond the overview).
constexpr float kStageLabelRef = 70.f;
constexpr float kWidgetLabelRef = 150.f;
constexpr float kMinLabelScale = 0.5f;
constexpr float kMinWidgetLabelScale = 0.6f;

std::vector<ui::TextRun> bodyRuns(const core::Document& doc, const std::string& body,
                                  std::vector<ObjectId>* targets = nullptr) {
    std::vector<ui::TextRun> runs;
    for (const core::TextSegment& seg : core::splitLinks(body)) {
        if (!seg.link) {
            runs.push_back({seg.text, th::kText});
        } else if (const Object* t = doc.find(*seg.link)) {
            const int tag = targets ? static_cast<int>(targets->size()) : -1;
            if (targets) targets->push_back(*seg.link);
            runs.push_back({widgets::titleOf(*t), th::kLink, tag, true});
        } else {
            runs.push_back({seg.text.empty() ? "usunięty obiekt" : seg.text, th::kTextMuted});
        }
    }
    return runs;
}

std::string_view bodyLabel(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::MindNode: return "Treść myśli";
        case ObjectKind::MindMap: return "Opis mapy";
        default: return "Opis";
    }
}

std::size_t noteCount(const core::Document& doc, const ObjectId& id) {
    std::size_t n = 0;
    for (const Object* k : doc.children(id)) n += k->kind == ObjectKind::Note;
    return n;
}

// Rounded label under a node, `scale` × the style's size (in the caller's units).
Rect nodeLabel(ui::Renderer& r, std::string_view text, Vec2 anchorTop, TextStyle style, float scale, float maxW,
               ui::Color color, bool patch = true) {
    const std::string s = ui::ellipsize(r, text, style, maxW / scale);
    const Vec2 sz = r.measureText(s, style) * scale;
    const Rect pill{anchorTop.x - sz.x / 2 - 5.f * scale, anchorTop.y, sz.x + 10.f * scale, sz.y + 2.f * scale};
    if (patch) r.fillRoundedRect(pill, pill.h / 2, th::kBackground.withAlpha(225));
    r.drawTextScaled(s, {pill.x + 5.f * scale, pill.y + 1.f * scale}, style, color, scale);
    return pill;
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

// First day shown by a calendar widget of `weeks` weeks: the Monday before the
// 1st of this month when today still fits, otherwise the Monday of this week.
core::TimeMs calendarStart(core::TimeMs now, int weeks) {
    const core::LocalDate d = core::localDate(now);
    const int first = core::weekdayMondayFirst(d.year, d.month, 1);
    if ((first + d.day - 1) / 7 < weeks) return core::localTime(d.year, d.month, 1 - first);
    return core::localTime(d.year, d.month, d.day - core::weekdayMondayFirst(d.year, d.month, d.day));
}
}  // namespace

// ---- layout ------------------------------------------------------------------------------

bool CanvasScreen::isMindHost() const {
    const Object* o = app_.doc().find(id_);
    return o && (o->kind == ObjectKind::MindMap || o->kind == ObjectKind::MindNode);
}

float CanvasScreen::stageSide() const { return std::clamp(content_.w - 2 * th::kPad, 280.f, 420.f); }

Vec2 CanvasScreen::widgetSize(ui::Renderer& r, const Object& o) {
    const float w = th::kWidgetWidth;
    switch (o.kind) {
        case ObjectKind::TaskList: {
            const std::size_t n = app_.doc().children(o.id).size();
            const auto limit = static_cast<std::size_t>(widgets::listRows(o));
            return {w, kHeaderH + static_cast<float>(std::min(n, limit)) * kRowH + kAddH + 8.f};
        }
        case ObjectKind::Calendar:
            return {w, kHeaderH + static_cast<float>(widgets::calendarWeeks(o)) * kCalCell};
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
        case ObjectKind::Task: return {w, kTaskCardH};
        default: return {w, 96.f};
    }
}

void CanvasScreen::layoutWidgets(ui::Renderer& r) {
    const core::Document& doc = app_.doc();
    const Object* host = doc.find(id_);
    items_.clear();
    if (!host) return;
    const bool mind = isMindHost();
    std::vector<std::size_t> unplaced;
    if (mind) {
        // The map pinned at the origin, its description right above it.
        const float s = stageSide();
        const float dh = descCard(r, *host, {0.f, 0.f, s, 0.f}, false, false);
        items_.push_back({id_, {0.f, -canvas::kGap - dh, s, dh}, true});
        items_.push_back({kStageId, {0.f, 0.f, s, s}, true});
    } else {
        const float dh = descCard(r, *host, {0.f, 0.f, th::kWidgetWidth, 0.f}, false, false);
        Rect rect{0.f, 0.f, th::kWidgetWidth, dh};
        if (host->descPosition) {
            rect.x = host->descPosition->x;
            rect.y = host->descPosition->y;
        } else {
            unplaced.push_back(0);
        }
        items_.push_back({id_, rect});
    }
    for (const Object* k : doc.children(id_)) {
        if (k->kind == ObjectKind::MindNode) continue;  // branches of the pinned map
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
        const Vec2 stageCenter{stageSide() / 2, stageSide() / 2};
        for (std::size_t i : unplaced) {
            const Vec2 size{items_[i].rect.w, items_[i].rect.h};
            const Vec2 p = mind ? canvas::placeNear(placed, size, stageCenter) : canvas::placeNew(placed, size, rowWidth);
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
        if (it.fixed) continue;
        const Object* o = doc.find(it.id);
        if (!o) continue;
        const core::Position p{std::round(it.rect.x), std::round(it.rect.y)};
        const std::optional<core::Position>& cur = it.id == id_ ? o->descPosition : o->position;
        if (cur && std::fabs(cur->x - p.x) <= 0.5f && std::fabs(cur->y - p.y) <= 0.5f) continue;
        if (it.id == id_) (void)doc.setDescPosition(it.id, p);
        else (void)doc.setPosition(it.id, p);
    }
}

void CanvasScreen::clampCamera(float slack) {
    const Rect b = canvas::bounds(items_);
    const float vw = (content_.w - 2 * th::kPad) / zoom_;
    const float vh = (content_.h - 2 * th::kPad - th::kFabSize - th::kPad) / zoom_;
    // Content larger than the view: its edges stop at the view's; smaller: it stays inside.
    const float x0 = std::min(b.x, b.right() - vw), x1 = std::max(b.x, b.right() - vw);
    const float y0 = std::min(b.y, b.bottom() - vh), y1 = std::max(b.y, b.bottom() - vh);
    camera_.x = std::clamp(camera_.x, x0 - slack, x1 + slack);
    camera_.y = std::clamp(camera_.y, y0 - slack, y1 + slack);
}

void CanvasScreen::zoomAt(Vec2 screen, float factor) {
    const float z = std::clamp(zoom_ * factor, kMinZoom, kMaxZoom);
    if (z == zoom_) return;
    // Keep the canvas point under `screen` where it is.
    const Vec2 rel = screen - origin_;
    const Vec2 c = camera_ + rel * (1.f / zoom_);
    zoom_ = z;
    camera_ = c - rel * (1.f / zoom_);
    clampCamera();
}

// ---- rendering ---------------------------------------------------------------------------

void CanvasScreen::addHit(Hit::Kind kind, const Rect& view, ObjectId id, ObjectId widget, bool flag) {
    const Rect visible = viewToScreen(view).intersection(content_);
    if (visible.w > 0 && visible.h > 0) hits_.push_back({kind, visible, std::move(id), std::move(widget), flag});
}

std::optional<CanvasScreen::Hit> CanvasScreen::hitTest(Vec2 p) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rect.contains(p)) return *it;
    }
    return std::nullopt;
}

void CanvasScreen::render(ui::Renderer& base, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    safe_ = safe;
    hits_.clear();
    taskSlots_.clear();
    listAreas_.clear();
    listViews_.clear();
    daySlots_.clear();
    mapCenters_.clear();
    base.clear(th::kBackground);
    const Object* self = app_.doc().find(id_);
    if (!self) return;

    const float top = viewport.y + safe.top + th::kTopBarHeight;
    content_ = {viewport.x + safe.left, top, viewport.w - safe.left - safe.right, viewport.bottom() - top};
    origin_ = {content_.x + th::kPad, content_.y + th::kPad};
    layoutWidgets(base);
    if (!cameraReady_) {
        if (isMindHost() && items_.size() >= 2) {
            // Centre the map, description at the top.
            const float vw = (content_.w - 2 * th::kPad) / zoom_;
            camera_ = {items_[1].rect.center().x - vw / 2, items_[0].rect.y};
        } else {
            const Rect b = canvas::bounds(items_);
            camera_ = {b.x, b.y};
        }
        cameraReady_ = true;
    }
    if (!widgetDrag_ && !taskDrag_) clampCamera();

    // Everything on the canvas is drawn in view coordinates through the zoom.
    ui::TransformRenderer r(base, origin_ * (1.f - zoom_), zoom_);
    base.pushClip(content_);
    const Vec2 v0 = screenToView({content_.x, content_.y});
    const Rect visible{v0.x, v0.y, content_.w / zoom_, content_.h / zoom_};

    // Dotted background, moving with the camera (sparser when zoomed out).
    const float dot = zoom_ < 0.6f ? 64.f : 32.f;
    const float ds = 2.f / zoom_;
    const float ox = std::fmod(origin_.x - camera_.x - visible.x, dot), oy = std::fmod(origin_.y - camera_.y - visible.y, dot);
    for (float y = visible.y + oy - dot; y < visible.bottom(); y += dot)
        for (float x = visible.x + ox - dot; x < visible.right(); x += dot)
            r.fillRect({x - ds / 2, y - ds / 2, ds, ds}, th::kDivider);

    const std::vector<canvas::Item>& shown = widgetDrag_ ? widgetDrag_->preview : items_;
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const Rect sr = toView(shown[i].rect);
        const bool culled = sr.right() < visible.x || sr.x > visible.right() || sr.bottom() < visible.y ||
                            sr.y > visible.bottom();
        if (shown[i].id == kStageId) {
            if (!culled) drawStage(r, sr);
            continue;
        }
        if (shown[i].id == id_) {  // the description card
            if (widgetDrag_ && i == widgetDrag_->index) {
                r.fillRoundedRect(sr, th::kRadius, th::kAccent.withAlpha(36));
                r.fillRoundedRect(sr.inset(2.f), th::kRadius - 2.f, th::kBackground.withAlpha(200));
            } else if (!culled) {
                descCard(r, *self, sr, true, !widgetDrag_ && !taskDrag_);
            }
            continue;
        }
        const Object* o = app_.doc().find(shown[i].id);
        if (!o) continue;
        if (widgetDrag_ && i == widgetDrag_->index) {
            if (widgetDrag_->attachTo.size() || widgetDrag_->target.any()) continue;  // going elsewhere
            // Where the widget will land (a mind map shows a faint copy of itself).
            if (o->kind == ObjectKind::MindMap) {
                drawMindMap(r, *o, sr, MapLook::Ghost);
            } else {
                r.fillRoundedRect(sr, th::kRadius, th::kAccent.withAlpha(36));
                r.fillRoundedRect(sr.inset(2.f), th::kRadius - 2.f, th::kBackground.withAlpha(200));
            }
            continue;
        }
        if (culled) continue;
        drawWidget(r, *o, sr, !widgetDrag_ && !taskDrag_, false);
    }
    if (widgetDrag_) {
        const Vec2 p = screenToView(widgetDrag_->finger) - widgetDrag_->grab;
        const Rect& c = widgetDrag_->preview[widgetDrag_->index].rect;
        drawInsertMarker(r, widgetDrag_->target, widgetDrag_->id);
        if (widgetDrag_->id == id_) {
            r.fillRoundedRect(Rect{p.x, p.y, c.w, c.h}.translated(0, 8).inset(-3.f), th::kRadius + 3.f,
                              th::kShadow.withAlpha(70));
            descCard(r, *self, {p.x, p.y, c.w, c.h}, true, false);
        } else if (const Object* o = app_.doc().find(widgetDrag_->id)) {
            drawWidget(r, *o, {p.x, p.y, c.w, c.h}, false, true);
        }
    }
    if (taskDrag_) {
        if (!taskDrag_->overDelete) drawInsertMarker(r, taskDrag_->target, taskDrag_->task);
        if (const Object* t = app_.doc().find(taskDrag_->task)) {
            const Vec2 p = screenToView(taskDrag_->finger) - taskDrag_->grab;
            const Rect row{p.x, p.y, taskDrag_->size.x, taskDrag_->size.y};
            if (taskDrag_->toCanvas) {
                const Rect card{p.x, p.y, th::kWidgetWidth, kTaskCardH};
                r.fillRoundedRect(card.translated(0, 8).inset(-3.f), th::kRadius + 3.f, th::kShadow.withAlpha(70));
                drawTaskCard(r, *t, card, false);
            } else {
                drawTaskRow(r, *t, row, true);
            }
        }
    }
    base.popClip();

    const Rect back = widgets::topBar(base, app_.doc(), id_, viewport, safe, app_.canGoBack(), 48.f);
    if (back.w > 0) hits_.push_back({Hit::Kind::Back, back, {}, {}});
    const Rect info{viewport.right() - safe.right - 52.f, viewport.y + safe.top + 6.f, 44.f, 44.f};
    widgets::infoButton(base, info);
    hits_.push_back({Hit::Kind::Info, info, id_, {}});

    if (widgetDrag_ || taskDrag_) {
        deleteZone_ = {viewport.x, viewport.y, viewport.w, top - viewport.y};
        const bool active = widgetDrag_ ? widgetDrag_->overDelete : taskDrag_->overDelete;
        widgets::deleteZone(base, deleteZone_, viewport.y + safe.top + th::kTopBarHeight / 2, active);
    } else {
        hits_.push_back({Hit::Kind::Fab, widgets::fab(base, viewport, safe), id_, {}});
    }
}

void CanvasScreen::drawInsertMarker(ui::Renderer& r, const DropTarget& t, const ObjectId& moving) {
    if (t.list.empty()) return;
    Rect area{};
    for (const ListArea& la : listAreas_)
        if (la.list == t.list) area = la.rect;
    float y = -1.f;
    std::size_t k = 0;
    for (const TaskSlot& s : taskSlots_) {
        if (s.list != t.list || s.task == moving) continue;
        if (k == t.index) y = s.rect.y;
        ++k;
        if (k == t.index) y = s.rect.bottom();
    }
    if (y < 0.f) y = area.y + kHeaderH;
    r.fillRoundedRect({area.x + 10.f, y - 2.f, area.w - 20.f, 4.f}, 2.f, th::kAccent);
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
        case ObjectKind::Task: drawTaskCard(r, o, rect, interactive); break;
        default: drawHeader(r, o, rect, {}); break;
    }
}

void CanvasScreen::drawHeader(ui::Renderer& r, const Object& o, const Rect& rect, std::string_view trailing,
                              bool glyph) {
    const float cy = rect.y + kHeaderH / 2;
    float tx = rect.x + 14.f;
    if (glyph) {
        const ui::Color kc = th::kindColor(o.kind);
        const Vec2 gc{rect.x + 23.f, cy};
        widgets::circle(r, gc, 11.f, kc);
        widgets::centeredText(r, {gc.x - 11.f, gc.y - 11.f, 22.f, 22.f}, th::kindGlyph(o.kind), TextStyle::Caption,
                              th::kSurface);
        tx = rect.x + 42.f;
    }
    const float tw = trailing.empty() ? 0.f : r.measureText(trailing, TextStyle::Caption).x + 8.f;
    const std::string title = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, rect.right() - 12.f - tw - tx);
    r.drawText(title, {tx, cy - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold, th::kText);
    if (!trailing.empty())
        r.drawText(trailing, {rect.right() - 12.f - tw + 8.f, cy - r.lineHeight(TextStyle::Caption) / 2},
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

void CanvasScreen::drawTaskCard(ui::Renderer& r, const Object& t, const Rect& rect, bool interactive) {
    const Rect box{rect.x + 14.f, rect.center().y - 12.f, 24.f, 24.f};
    widgets::checkbox(r, box, t.done, th::kindColor(ObjectKind::Task));
    if (interactive) addHit(Hit::Kind::TaskDone, {rect.x, rect.y, 52.f, rect.h}, t.id, t.id);
    const float tx = box.right() + 12.f;
    const float avail = rect.right() - 12.f - tx;
    std::string sub;
    if (t.schedule) sub = core::formatLocalDateTime(t.schedule->startMs);
    if (const std::size_t n = app_.doc().children(t.id).size()) sub += (sub.empty() ? "" : " · ") + th::elementCount(n);
    if (sub.empty()) sub = "Zadanie";
    const float lh = r.lineHeight(TextStyle::Body), ch = r.lineHeight(TextStyle::Caption);
    const float ty = rect.center().y - (lh + ch) / 2;
    const std::string title = ui::ellipsize(r, widgets::titleOf(t), TextStyle::BodyBold, avail);
    r.drawText(title, {tx, ty}, TextStyle::BodyBold, t.done ? th::kTextMuted : th::kText);
    if (t.done) r.fillRect({tx, ty + lh * 0.55f, r.measureText(title, TextStyle::BodyBold).x, 1.5f}, th::kTextMuted);
    r.drawText(ui::ellipsize(r, sub, TextStyle::Caption, avail), {tx, ty + lh}, TextStyle::Caption, th::kTextMuted);
}

void CanvasScreen::drawList(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    const auto tasks = app_.doc().children(o.id);
    drawHeader(r, o, rect, std::to_string(tasks.size()));
    listAreas_.push_back({o.id, rect});
    const std::size_t limit = static_cast<std::size_t>(widgets::listRows(o));
    const std::size_t visibleRows = std::min(tasks.size(), limit);
    const Rect rows{rect.x, rect.y + kHeaderH, rect.w, static_cast<float>(visibleRows) * kRowH};
    // Longer than its limit: the rows scroll inside the widget.
    const float maxScroll = std::max(0.f, static_cast<float>(tasks.size()) * kRowH - rows.h);
    float& scroll = listScroll_[o.id];
    scroll = std::clamp(scroll, 0.f, maxScroll);
    if (maxScroll > 0.f) listViews_.push_back({o.id, rows, maxScroll});

    r.pushClip(rows);
    float y = rows.y - scroll;
    for (std::size_t i = 0; i < tasks.size(); ++i, y += kRowH) {
        const Rect row{rect.x + 6.f, y, rect.w - 12.f, kRowH};
        if (row.bottom() <= rows.y || row.y >= rows.bottom()) continue;
        const Object& t = *tasks[i];
        r.fillRect({row.x + 8.f, row.y, row.w - 16.f, 1.f}, th::kDivider);
        const bool dragged = taskDrag_ && taskDrag_->task == t.id;
        if (dragged) r.fillRoundedRect(row.inset(2.f), 8.f, th::kSurfaceAlt);
        else drawTaskRow(r, t, row, false);
        const Rect shownRow = row.intersection(rows);
        taskSlots_.push_back({t.id, o.id, shownRow});
        if (interactive) {
            addHit(Hit::Kind::TaskRow, shownRow, t.id, o.id);
            addHit(Hit::Kind::TaskDone, Rect{row.x, row.y, 44.f, row.h}.intersection(rows), t.id, o.id);
        }
    }
    r.popClip();
    if (maxScroll > 0.f) {  // scroll bar
        const float barH = std::max(16.f, rows.h * rows.h / (rows.h + maxScroll));
        const float barY = rows.y + (rows.h - barH) * (scroll / maxScroll);
        r.fillRoundedRect({rect.right() - 5.f, barY, 3.f, barH}, 1.5f, th::kTextMuted.withAlpha(110));
    }
    const Rect add{rect.x + 6.f, rows.bottom(), rect.w - 12.f, kAddH};
    r.fillRoundedRect(add.inset(2.f, 4.f), 8.f, th::kSurfaceAlt.withAlpha(140));
    r.drawText("+  Dodaj zadanie", {add.x + 12.f, add.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body,
               th::kAccent);
    if (interactive) addHit(Hit::Kind::AddTask, add, o.id, o.id);
}

void CanvasScreen::drawCalendar(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    (void)interactive;
    const core::TimeMs now = app_.doc().now();
    const core::LocalDate today = core::localDate(now);
    const core::TimeMs todayStart = core::startOfLocalDay(now);
    const std::string label = std::string(th::monthName(today.month)) + " " + std::to_string(today.year);
    drawHeader(r, o, rect, label, false);

    const int weeks = widgets::calendarWeeks(o);
    const core::TimeMs start = calendarStart(now, weeks);
    const core::LocalDate s0 = core::localDate(start);
    // The grid fills the card edge to edge below the header.
    const float cw = rect.w / 7.f;
    const float gy = rect.y + kHeaderH;
    const float gh = static_cast<float>(weeks) * kCalCell;
    const float rad = th::kRadius;

    // Weekends: a subtle shade (the bottom-right corner follows the card's rounding).
    const ui::Color shade = th::kWeekend;
    r.fillRect({rect.x + 5.f * cw, gy, cw, gh}, shade);
    r.fillRect({rect.x + 6.f * cw, gy, cw, gh - rad}, shade);
    r.fillRect({rect.x + 6.f * cw, gy + gh - rad, cw - rad, rad}, shade);
    r.fillRoundedRect({rect.right() - 2 * rad, gy + gh - 2 * rad, 2 * rad, 2 * rad}, rad, shade);

    // Events per day.
    std::map<core::TimeMs, std::vector<const Object*>> events;
    for (const Object* t : app_.doc().children(o.id)) {
        if (t->schedule) events[core::startOfLocalDay(t->schedule->startMs)].push_back(t);
    }
    for (auto& [day, list] : events) {
        std::stable_sort(list.begin(), list.end(),
                         [](const Object* a, const Object* b) { return a->schedule->startMs < b->schedule->startMs; });
    }

    const ui::Color cc = th::kindColor(ObjectKind::Calendar);
    const float numScale = 0.5f;  // day numbers at half the caption size
    const float numH = r.lineHeight(TextStyle::Caption) * numScale;
    // Zoomed in far enough, the cells show event names instead of marks.
    const float nameScale = std::max(0.3f, 0.72f / zoom_);
    const float nameH = r.lineHeight(TextStyle::Caption) * nameScale;
    const bool names = nameScale <= 0.45f;
    const DropTarget* target = widgetDrag_ ? &widgetDrag_->target : (taskDrag_ ? &taskDrag_->target : nullptr);
    for (int i = 0; i < weeks * 7; ++i) {
        const core::TimeMs day = core::localTime(s0.year, s0.month, s0.day + i);
        const core::LocalDate d = core::localDate(day);
        const Rect c{rect.x + cw * static_cast<float>(i % 7), gy + kCalCell * static_cast<float>(i / 7), cw, kCalCell};
        if (target && target->calendar == o.id && target->day == day) r.fillRect(c, th::kAccent.withAlpha(60));
        else if (day == todayStart) r.fillRect(c, th::kAccent.withAlpha(28));
        const bool inMonth = d.month == today.month && d.year == today.year;
        const ui::Color nc = day == todayStart ? th::kAccent : (inMonth ? th::kText : th::kTextMuted.withAlpha(150));
        r.drawTextScaled(std::to_string(d.day), {c.x + 3.f, c.y + 2.f}, day == todayStart ? TextStyle::BodyBold
                                                                                           : TextStyle::Caption,
                         nc, numScale);
        if (auto it = events.find(day); it != events.end()) {
            const auto& list = it->second;
            const float top = c.y + 3.f + numH;
            if (names) {
                const int fit = std::max(1, static_cast<int>((c.bottom() - 1.f - top) / nameH));
                for (int k = 0; k < static_cast<int>(list.size()) && k < fit; ++k) {
                    const Object& t = *list[static_cast<std::size_t>(k)];
                    const bool last = k == fit - 1 && static_cast<int>(list.size()) > fit;
                    const std::string text = last ? "+" + std::to_string(list.size() - static_cast<std::size_t>(k))
                                                  : ui::ellipsize(r, widgets::titleOf(t), TextStyle::Caption,
                                                                  (c.w - 4.f) / nameScale);
                    const Rect line{c.x + 1.f, top + nameH * static_cast<float>(k), c.w - 2.f, nameH};
                    if (!last) r.fillRoundedRect(line, 1.5f, t.done ? th::kSurfaceAlt : cc.withAlpha(45));
                    r.drawTextScaled(text, {line.x + 1.5f, line.y}, TextStyle::Caption,
                                     t.done ? th::kTextMuted : th::kText, nameScale);
                }
            } else {
                // Short bars, one per event (up to three).
                for (std::size_t k = 0; k < list.size() && k < 3; ++k) {
                    r.fillRoundedRect({c.x + 3.f, top + 2.f + 4.f * static_cast<float>(k), c.w - 6.f, 2.5f}, 1.f,
                                      list[k]->done ? th::kTextMuted.withAlpha(120) : cc);
                }
            }
        }
        daySlots_.push_back({o.id, day, c});
    }
    // Faint grid.
    const ui::Color line = th::kDivider.withAlpha(150);
    for (int i = 0; i < weeks; ++i) r.fillRect({rect.x, gy + kCalCell * static_cast<float>(i), rect.w, 1.f}, line);
    for (int i = 1; i < 7; ++i) r.fillRect({rect.x + cw * static_cast<float>(i), gy, 1.f, gh}, line);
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
    if (look == MapLook::Normal)
        mapCenters_.push_back({o.id, s.nodes[0].pos, std::max(s.nodes[0].radius + 12.f, 30.f)});

    if (look == MapLook::Lifted) {  // soft shadow under every node while carried
        for (const fractal::Node& n : s.nodes)
            widgets::circle(r, n.pos + Vec2{0.f, 6.f}, radius(n) + 2.f, th::kShadow.withAlpha(60));
    }
    if (widgetDrag_ && widgetDrag_->attachTo == o.id) {  // a map is about to be attached here
        widgets::circle(r, s.nodes[0].pos, s.nodes[0].radius + 14.f, th::kAccent.withAlpha(50));
        widgets::circle(r, s.nodes[0].pos, s.nodes[0].radius + 7.f, th::kAccent.withAlpha(90));
    }
    for (std::size_t i = 1; i < s.nodes.size(); ++i) {
        const auto& n = s.nodes[i];
        const auto& p = s.nodes[static_cast<std::size_t>(n.parent)];
        r.drawLine(p.pos, n.pos, std::clamp(n.bound * 0.05f, 1.f, 3.f), tint(nc.withAlpha(150)));
    }
    for (std::size_t i = 1; i < s.nodes.size(); ++i) widgets::circle(r, s.nodes[i].pos, radius(s.nodes[i]), tint(nc));
    widgets::circle(r, s.nodes[0].pos, s.nodes[0].radius, tint(th::kindColor(ObjectKind::MindMap)));

    // Zoomed in: names of the branches big enough on screen.
    if (!ghost) {
        for (std::size_t i = 1; i < s.nodes.size(); ++i) {
            const auto& n = s.nodes[i];
            const float onScreen = std::min(1.f, n.bound * zoom_ / kWidgetLabelRef);
            if (onScreen < kMinWidgetLabelScale) continue;
            const Object* b = app_.doc().find(n.id);
            if (!b) continue;
            nodeLabel(r, widgets::titleOf(*b), {n.pos.x, n.pos.y + radius(n) + 1.f}, TextStyle::Body,
                      onScreen / zoom_, std::max(40.f, n.bound * 1.6f), th::kText);
        }
    }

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

float CanvasScreen::descCard(ui::Renderer& r, const Object& o, const Rect& rect, bool paint, bool interactive) {
    const core::Document& doc = app_.doc();
    const bool isTask = o.kind == ObjectKind::Task;
    const bool hasDone = isTask && o.id != core::kRootId;
    const float x = rect.x, w = rect.w;
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    // Long-pressing anywhere on a task canvas's card moves it (the thought's card is pinned).
    const ObjectId wid = isMindHost() ? ObjectId{} : o.id;
    float y = rect.y;
    if (paint) {
        r.fillRoundedRect(Rect{x, y, w, rect.h}.translated(0, 2), th::kRadius, th::kShadow);
        r.fillRoundedRect({x, y, w, rect.h}, th::kRadius, th::kSurface);
        if (interactive) addHit(Hit::Kind::Card, {x, y, w, rect.h}, o.id, wid);
    }

    // Title (and done).
    if (paint) {
        drawHeader(r, o, {x, y, w - (hasDone ? 40.f : 0.f), kHeaderH}, {});
        if (interactive) addHit(Hit::Kind::Title, {x, y, w - (hasDone ? 52.f : 0.f), kHeaderH}, o.id, wid);
        if (hasDone) {
            const Rect box{x + w - 14.f - 24.f, y + kHeaderH / 2 - 12.f, 24.f, 24.f};
            widgets::checkbox(r, box, o.done, th::kindColor(ObjectKind::Task));
            if (interactive) addHit(Hit::Kind::Done, {x + w - 52.f, y, 52.f, kHeaderH}, o.id, wid);
        }
    }
    y += kHeaderH;

    // A task: deadline and super-task.
    if (isTask) {
        std::string when = "Bez terminu";
        if (o.schedule) {
            when = "Termin: " + (o.schedule->allDay ? core::formatLocalDate(o.schedule->startMs)
                                                   : core::formatLocalDateTime(o.schedule->startMs));
        }
        if (paint) r.drawText(ui::ellipsize(r, when, TextStyle::Caption, w - 28.f), {x + 14.f, y}, TextStyle::Caption,
                              o.schedule ? th::kText : th::kTextMuted);
        y += capH + 6.f;
        const std::string_view a = o.schedule ? "Zmień termin" : "Ustaw termin";
        const std::string_view b = "+ Nadzadanie";
        const float aw = r.measureText(a, TextStyle::Caption).x + 20.f;
        const float bw = r.measureText(b, TextStyle::Caption).x + 20.f;
        const Rect pa{x + 14.f, y, aw, 30.f}, pb{pa.right() + 8.f, y, bw, 30.f};
        if (paint) {
            for (const auto& [pill, text] : {std::pair{pa, a}, std::pair{pb, b}}) {
                r.fillRoundedRect(pill, 15.f, th::kSurfaceAlt);
                widgets::centeredText(r, pill, text, TextStyle::Caption, th::kAccent);
            }
            if (interactive) {
                addHit(Hit::Kind::Deadline, pa.inset(-2.f), o.id, wid);
                addHit(Hit::Kind::SuperTask, pb.inset(-2.f), o.id, wid);
            }
        }
        y += 30.f + 10.f;
    }

    // Text with links.
    if (paint) r.drawText(bodyLabel(o.kind), {x + 14.f, y}, TextStyle::Caption, th::kTextMuted);
    y += capH + 4.f;
    std::vector<ObjectId> targets;
    std::vector<ui::TextRun> runs;
    if (o.body.empty()) runs.push_back({"Dotknij, aby dodać tekst i linki…", th::kTextMuted});
    else runs = bodyRuns(doc, o.body, &targets);
    auto block = ui::layoutRuns(r, runs, TextStyle::Body, w - 28.f);
    const float textH = std::min(block.height, kDescMaxLines * lh);
    if (paint) {
        const Vec2 origin{x + 14.f, y};
        r.pushClip({origin.x - 2.f, origin.y, w - 24.f, textH});
        ui::drawTextBlock(r, block, origin, TextStyle::Body);
        r.popClip();
        if (interactive) {
            addHit(Hit::Kind::Body, {x, y - capH - 4.f, w, textH + capH + 10.f}, o.id, wid);
            for (const ui::PlacedFragment& f : block.fragments) {
                if (f.tag < 0 || f.pos.y >= textH) continue;
                addHit(Hit::Kind::Link, Rect{origin.x + f.pos.x, origin.y + f.pos.y, f.width, lh}.inset(-2.f, -4.f),
                       targets[static_cast<std::size_t>(f.tag)], wid);
            }
        }
    }
    y += textH + 10.f;

    // Relations (outgoing, then "mentioned in"), each removable.
    const auto row = [&](const ObjectId& id, bool outgoing) {
        const Object* t = doc.find(id);
        if (!t) return;
        if (paint) {
            const Rect rr{x + 8.f, y, w - 16.f, kRelH - 4.f};
            r.fillRoundedRect(rr, 8.f, th::kBackground);
            r.fillRoundedRect({rr.x + 8.f, rr.center().y - 4.f, 8.f, 8.f}, 4.f, th::kindColor(t->kind));
            widgets::arrow(r, {rr.x + 30.f, rr.center().y}, outgoing, th::kTextMuted);
            const float removeW = 36.f, tx = rr.x + 44.f;
            r.drawText(ui::ellipsize(r, widgets::titleOf(*t), TextStyle::Body, rr.right() - removeW - tx - 4.f),
                       {tx, rr.center().y - lh / 2}, TextStyle::Body, th::kLink);
            widgets::cross(r, {rr.right() - removeW / 2, rr.center().y}, 4.5f, th::kTextMuted);
            if (interactive) {
                addHit(Hit::Kind::Relation, rr, id, wid);
                addHit(Hit::Kind::RemoveRelation, {rr.right() - removeW, rr.y, removeW, rr.h}, id, wid, outgoing);
            }
        }
        y += kRelH;
    };
    for (const ObjectId& id : doc.outgoingLinks(o.id)) row(id, true);
    for (const ObjectId& id : doc.backlinks(o.id)) row(id, false);
    if (paint) {
        const Rect add{x + 8.f, y, w - 16.f, kRelH - 4.f};
        r.drawText("+  Powiązanie", {add.x + 8.f, add.center().y - lh / 2}, TextStyle::Body, th::kAccent);
        if (interactive) addHit(Hit::Kind::AddRelation, add, o.id, wid);
    }
    y += kRelH + 4.f;
    return y - rect.y;
}

void CanvasScreen::drawStage(ui::Renderer& r, const Rect& rect) {
    const core::Document& doc = app_.doc();
    const Object* center = doc.find(id_);
    stageNodes_.clear();
    stageLabels_.clear();
    if (!center) return;
    addHit(Hit::Kind::Stage, rect, id_, {});
    const float side = std::min(rect.w, rect.h);
    // Deeper branches appear as they grow big enough on screen.
    stageNodes_ = fractal::layout(doc, id_, rect.center(), side / 2 - 8.f, std::max(0.4f, 1.5f / zoom_));
    fractal::fit(stageNodes_, rect.center(), side / 2 - 20.f, 2.6f);

    const ui::Color nodeColor = th::kindColor(ObjectKind::MindNode);
    const ui::Color centerColor = th::kindColor(center->kind);
    for (std::size_t i = 1; i < stageNodes_.size(); ++i) {
        const auto& n = stageNodes_[i];
        const auto& p = stageNodes_[static_cast<std::size_t>(n.parent)];
        const auto alpha = static_cast<std::uint8_t>(std::max(90, 210 - 30 * n.depth));
        r.drawLine(p.pos, n.pos, std::clamp(n.bound * 0.05f, 0.6f, 4.f), nodeColor.withAlpha(alpha));
    }
    for (std::size_t i = 0; i < stageNodes_.size(); ++i) {
        const auto& n = stageNodes_[i];
        const float rad = std::max(n.radius, 1.5f / zoom_);
        if (i == 0) {
            widgets::circle(r, n.pos, rad + 3.f, th::kSurface);
            widgets::circle(r, n.pos, rad, centerColor);
        } else {
            widgets::circle(r, n.pos, rad, nodeColor);
        }
        if (n.hiddenChildren && rad * zoom_ > 3.f) {
            // More branches than can be drawn: three dots beyond the node.
            const Vec2 dir{std::cos(n.angle), std::sin(n.angle)};
            for (int k = 1; k <= 3; ++k)
                widgets::circle(r, n.pos + dir * (rad + (3.f * static_cast<float>(k) + 2.f) / zoom_), 1.f / zoom_,
                                nodeColor);
        }
        if (const std::size_t notes = noteCount(doc, n.id); notes > 0 && i > 0 && rad * zoom_ > 4.f) {
            const Vec2 b{n.pos.x + rad * 0.75f, n.pos.y - rad * 0.75f};
            widgets::circle(r, b, std::max(3.f / zoom_, rad * 0.28f), th::kindColor(ObjectKind::Note));
        }
    }
    // Labels: full size at a big enough disc on screen, never larger than normal text.
    for (std::size_t i = 0; i < stageNodes_.size(); ++i) {
        const auto& n = stageNodes_[i];
        const Object* o = doc.find(n.id);
        if (!o) continue;
        if (i == 0) {
            stageLabels_.emplace_back(0, nodeLabel(r, widgets::titleOf(*o), {n.pos.x, n.pos.y + n.radius + 6.f},
                                                   TextStyle::BodyBold, 1.f, std::max(120.f, n.bound * 0.9f), th::kText));
            continue;
        }
        const float onScreen = std::min(1.f, n.bound * zoom_ / kStageLabelRef);
        if (onScreen < kMinLabelScale) continue;
        stageLabels_.emplace_back(static_cast<int>(i),
                                  nodeLabel(r, widgets::titleOf(*o), {n.pos.x, n.pos.y + n.radius + 3.f / zoom_},
                                            TextStyle::Body, onScreen / zoom_, std::max(70.f, n.bound * 1.7f),
                                            th::kText));
    }
    if (stageNodes_.size() == 1) {
        const std::string_view hint = "Dotknij +, aby dodać odgałęzienie";
        const Vec2 sz = r.measureText(hint, TextStyle::Caption);
        r.drawText(hint, {rect.center().x - sz.x / 2, rect.center().y + stageNodes_[0].radius + 40.f},
                   TextStyle::Caption, th::kTextMuted);
    }
}

int CanvasScreen::stageNodeAt(Vec2 p) const {
    for (auto it = stageLabels_.rbegin(); it != stageLabels_.rend(); ++it) {
        if (it->second.inset(-2.f).contains(p)) return it->first;
    }
    int best = -1;
    float bestScore = 1e9f;
    for (std::size_t i = 0; i < stageNodes_.size(); ++i) {
        const auto& n = stageNodes_[i];
        const float hitR = std::max(n.radius + 4.f / zoom_, 18.f / zoom_);
        const float d = std::hypot(p.x - n.pos.x, p.y - n.pos.y);
        if (d > hitR) continue;
        const float score = d / hitR;  // closest relative to its size
        if (score < bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void CanvasScreen::showThoughtActions(const ObjectId& id, bool isCenter) {
    const core::Document& doc = app_.doc();
    const Object* o = doc.find(id);
    if (!o) return;
    const Object* parent = doc.find(o->parent);
    std::vector<Action> actions;
    if (!isCenter) actions.push_back({"Otwórz", [this, id] { app_.navigateTo(id); }});
    actions.push_back({"Dodaj odgałęzienie", [this, id] { app_.createAndName(id, ObjectKind::MindNode); }});
    actions.push_back({"Dodaj notatkę", [this, id] { app_.createAndName(id, ObjectKind::Note); }});
    actions.push_back({"Zmień nazwę", [this, id] { app_.editTitle(id); }});
    if (o->kind == ObjectKind::MindNode) {
        if (parent && parent->kind == ObjectKind::MindNode)
            actions.push_back({"Przenieś do nadmyśli", [this, id] { app_.moveThoughtUp(id); }});
        actions.push_back({"Przenieś do…", [this, id] { app_.moveThoughtTo(id); }});
        actions.push_back({"Odłącz jako osobną mapę", [this, id] { app_.detachThought(id); }});
    } else {
        actions.push_back({"Doczep do innej mapy…", [this, id] { app_.moveThoughtTo(id); }});
    }
    actions.push_back({"Usuń", [this, id] { app_.removeObject(id); }, true});
    app_.showActions(widgets::titleOf(*o), std::move(actions));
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

CanvasScreen::DropTarget CanvasScreen::dropTargetAt(Vec2 v, const ObjectId& moving) const {
    DropTarget t;
    for (const ListArea& la : listAreas_) {
        if (!la.rect.contains(v)) continue;
        t.list = la.list;
        for (const TaskSlot& s : taskSlots_) {
            if (s.list == la.list && s.task != moving && s.rect.center().y < v.y) ++t.index;
        }
        // Rows scrolled out above the visible ones count too.
        if (auto it = listScroll_.find(la.list); it != listScroll_.end()) {
            t.index += static_cast<std::size_t>(std::max(0.f, std::floor(it->second / kRowH)));
        }
        return t;
    }
    for (const DaySlot& ds : daySlots_) {
        if (ds.rect.contains(v)) {
            t.calendar = ds.calendar;
            t.day = ds.day;
            return t;
        }
    }
    return t;
}

void CanvasScreen::updateDrag() {
    if (widgetDrag_) {
        WidgetDrag& d = *widgetDrag_;
        d.overDelete = deleteZone_.contains(d.finger);
        const Vec2 fv = screenToView(d.finger);
        const Vec2 wanted = toCanvas(fv - d.grab);
        d.preview = items_;
        d.target = {};
        d.attachTo.clear();
        const Object* o = app_.doc().find(d.id);
        if (o && o->kind == ObjectKind::MindMap) {
            for (const MapCenter& m : mapCenters_) {
                if (m.map != d.id && std::hypot(fv.x - m.pos.x, fv.y - m.pos.y) < m.radius) d.attachTo = m.map;
            }
        } else if (o && o->kind == ObjectKind::Task && d.id != id_) {
            d.target = dropTargetAt(fv, d.id);
        }
        if (d.index < d.preview.size() && d.attachTo.empty() && !d.target.any()) {
            d.preview[d.index].rect.x = wanted.x;
            d.preview[d.index].rect.y = wanted.y;
            canvas::drop(d.preview, d.index, wanted);
        }
    }
    if (taskDrag_) {
        TaskDrag& d = *taskDrag_;
        d.overDelete = deleteZone_.contains(d.finger);
        d.target = {};
        d.toCanvas = false;
        if (d.overDelete) return;
        const Vec2 fv = screenToView(d.finger);
        d.target = dropTargetAt(fv, d.task);
        if (d.target.any() || isMindHost() || !content_.contains(d.finger)) return;
        // Over free canvas (not on a widget): the task becomes a card here.
        const Vec2 c = toCanvas(fv);
        d.toCanvas = std::none_of(items_.begin(), items_.end(), [&](const canvas::Item& it) { return it.rect.contains(c); });
    }
}

void CanvasScreen::scheduleOnDay(const ObjectId& task, const ObjectId& calendar, core::TimeMs day) {
    core::Document& doc = app_.doc();
    const Object* t = doc.find(task);
    if (!t) return;
    if (t->parent != calendar) {
        if (auto s = doc.move(task, calendar, doc.children(calendar).size()); !s) {
            app_.showMessage(s.error().message);
            return;
        }
        t = doc.find(task);
    }
    core::TimeMs timeOfDay = 9 * core::kHourMs, duration = core::kHourMs;
    if (t && t->schedule) {
        timeOfDay = t->schedule->startMs - core::startOfLocalDay(t->schedule->startMs);
        duration = t->schedule->endMs - t->schedule->startMs;
    }
    const core::TimeMs start = day + timeOfDay;
    (void)doc.setSchedule(task, core::Schedule{start, start + duration, t && t->schedule && t->schedule->allDay});
    const core::LocalDate ld = core::localDate(start);
    app_.showMessage("Zaplanowano na " + std::to_string(ld.day) + " " + std::string(th::monthGenitive(ld.month)));
}

void CanvasScreen::finishWidgetDrag(const WidgetDrag& d) {
    core::Document& doc = app_.doc();
    if (d.overDelete) {
        if (d.id == id_) return;  // the description card stays
        app_.removeObject(d.id);
        return;
    }
    if (!d.attachTo.empty()) {
        if (auto s = doc.moveAs(d.id, d.attachTo, doc.children(d.attachTo).size(), ObjectKind::MindNode); !s) {
            app_.showMessage(s.error().message);
        } else if (const Object* t = doc.find(d.attachTo)) {
            app_.showMessage("Doczepiono do mapy „" + widgets::titleOf(*t) + "”");
        }
        return;
    }
    if (!d.target.list.empty()) {
        if (auto s = doc.move(d.id, d.target.list, d.target.index); !s) app_.showMessage(s.error().message);
        return;
    }
    if (!d.target.calendar.empty()) {
        scheduleOnDay(d.id, d.target.calendar, d.target.day);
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
    if (!d.target.list.empty()) {
        if (d.target.list == d.fromList) (void)doc.reorder(d.task, d.target.index);
        else if (auto s = doc.move(d.task, d.target.list, d.target.index); !s) app_.showMessage(s.error().message);
        return;
    }
    if (!d.target.calendar.empty()) {
        scheduleOnDay(d.task, d.target.calendar, d.target.day);
        return;
    }
    if (d.toCanvas) {
        const Vec2 c = toCanvas(screenToView(d.finger) - d.grab);
        if (auto s = doc.move(d.task, id_, doc.children(id_).size()); !s) {
            app_.showMessage(s.error().message);
            return;
        }
        (void)doc.setPosition(d.task, {std::round(c.x), std::round(c.y)});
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
                case Hit::Kind::TaskRow:
                case Hit::Kind::Link:
                case Hit::Kind::Relation: app_.navigateTo(hit->id); break;
                case Hit::Kind::TaskDone:
                case Hit::Kind::Done:
                    if (const Object* t = doc.find(hit->id)) (void)doc.setDone(hit->id, !t->done);
                    break;
                case Hit::Kind::AddTask: app_.createAndName(hit->id, ObjectKind::Task); break;
                case Hit::Kind::Card: break;
                case Hit::Kind::Title: app_.editTitle(id_); break;
                case Hit::Kind::Body: app_.editBody(id_); break;
                case Hit::Kind::RemoveRelation:
                    if (hit->flag) app_.removeLink(id_, hit->id);
                    else app_.removeLink(hit->id, id_);
                    break;
                case Hit::Kind::AddRelation: {
                    const ObjectId self = id_;
                    app_.pickObject(self, "Powiąż z…", [this, self](const ObjectId& target) {
                        if (auto s = app_.doc().addReference(self, target); !s) app_.showMessage(s.error().message);
                    });
                    break;
                }
                case Hit::Kind::Deadline: app_.setDeadline(id_); break;
                case Hit::Kind::SuperTask: app_.addSuperTask(id_); break;
                case Hit::Kind::Stage: {
                    const int i = stageNodeAt(screenToView(g.pos));
                    if (i > 0) app_.navigateTo(stageNodes_[static_cast<std::size_t>(i)].id);
                    else if (i == 0) showThoughtActions(id_, true);
                    break;
                }
            }
            break;
        }
        case Gesture::Type::LongPress: {
            auto hit = hitTest(g.pos);
            if (!hit) return;
            velocity_ = {};
            if (hit->kind == Hit::Kind::Stage) {
                if (const int i = stageNodeAt(screenToView(g.pos)); i >= 0)
                    showThoughtActions(stageNodes_[static_cast<std::size_t>(i)].id, i == 0);
                return;
            }
            if (hit->widget.empty()) return;
            const Vec2 fv = screenToView(g.pos);
            if (hit->kind == Hit::Kind::TaskRow || (hit->kind == Hit::Kind::TaskDone && hit->widget != hit->id)) {
                for (const TaskSlot& s : taskSlots_) {
                    if (s.task != hit->id) continue;
                    TaskDrag d;
                    d.task = s.task;
                    d.fromList = s.list;
                    d.grab = fv - Vec2{s.rect.x, s.rect.y};
                    d.finger = d.start = g.pos;
                    d.size = {s.rect.w, kRowH};
                    taskDrag_ = d;
                    updateDrag();
                    return;
                }
                return;
            }
            for (std::size_t i = 0; i < items_.size(); ++i) {
                if (items_[i].id != hit->widget || items_[i].fixed) continue;
                WidgetDrag d;
                d.index = i;
                d.id = items_[i].id;
                const Rect sr = toView(items_[i].rect);
                d.grab = fv - Vec2{sr.x, sr.y};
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
        case Gesture::Type::Pan: {
            if (widgetDrag_ || taskDrag_ || pinching_) break;
            if (!panning_) {
                // A pan that starts on a scrolling list scrolls the list.
                panning_ = true;
                panList_.clear();
                const Vec2 startView = screenToView(g.pos - g.delta);
                for (const ListView& lv : listViews_)
                    if (lv.rows.contains(startView)) panList_ = lv.list;
            }
            if (!panList_.empty()) {
                listScroll_[panList_] -= g.delta.y / zoom_;  // clamped when drawn
                break;
            }
            camera_ = camera_ - g.delta * (1.f / zoom_);
            velocity_ = {};
            clampCamera();
            break;
        }
        case Gesture::Type::PanEnd:
            if (panList_.empty() && !pinching_) velocity_ = g.velocity * (-1.f / zoom_);
            panning_ = false;
            panList_.clear();
            break;
        case Gesture::Type::Pinch:
            pinching_ = true;
            panning_ = false;
            panList_.clear();
            velocity_ = {};
            zoomAt(g.pos, g.scale);
            camera_ = camera_ - g.delta * (1.f / zoom_);
            clampCamera();
            break;
        case Gesture::Type::PinchEnd: pinching_ = false; break;
        case Gesture::Type::Cancel:
            cancelDrag();
            panning_ = false;
            panList_.clear();
            break;
    }
}

void CanvasScreen::onScroll(const ui::ScrollEvent& e) {
    if (e.zoom) {
        zoomAt(e.pos, std::pow(1.12f, e.dy / 48.f));
        return;
    }
    const Vec2 v = screenToView(e.pos);
    for (const ListView& lv : listViews_) {
        if (lv.rows.contains(v)) {
            listScroll_[lv.list] -= e.dy / zoom_;
            return;
        }
    }
    camera_.y -= e.dy / zoom_;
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
        const float edge = 36.f, speed = 600.f * dt / zoom_;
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
