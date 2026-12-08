#include "drugie/app/CanvasScreen.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <set>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/AlphaRenderer.hpp"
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
constexpr float kCalendarWidthRatio = 0.7f;  // calendar widgets are narrower than the others
constexpr float kTaskCardH = 64.f;
constexpr float kMapRadius = 118.f;  // disc the fractal preview is fitted into
constexpr float kMapMargin = 10.f;   // empty space kept around the branches
constexpr float kNoteInset = 7.f;     // note text margin (sides; bottom is the same)
constexpr float kNoteTitleRatio = 1.3f;  // a note's title is this much larger than its text (at most)
constexpr float kNoteMinW = 90.f, kNoteMinH = 60.f, kNoteHandle = 28.f;
// A note narrower than a widget has its title (and header) scaled down with it.
float noteTitleScale(float width) { return std::clamp(width / th::kWidgetWidth, 0.3f, 1.f); }
// Largest scale of a note's text: about 30% smaller than its title (same base font size).
float noteTextMaxScale(float width) { return noteTitleScale(width) / kNoteTitleRatio; }
constexpr float kNoteMaxLines = 7.f;
constexpr float kDescMaxLines = 12.f;
constexpr float kRelH = 36.f;
constexpr float kAgendaRowH = 34.f;
// A day's hour axis.
constexpr float kHourH = 44.f;        // one hour
constexpr float kLaneW = 184.f;       // events and their flags, left of the axis
constexpr float kAxisTaskGap = 22.f;  // axis to the task cards
constexpr float kAxisTaskW = 156.f;
constexpr float kAxisTaskH = 46.f;
constexpr float kCapsuleW = 14.f;
constexpr float kAllDayH = 28.f;
constexpr float kAxisMargin = 14.f;   // above 0:00 and below 24:00
const ObjectId kStageId = "#stage";  // item of the pinned map (not an object)

// Labels of branches: on the pinned map they reach full size at a disc of
// kStageLabelRef on screen and show from half of it; on a map widget they
// appear only when zoomed in (detail beyond the overview).
constexpr float kStageLabelRef = 70.f;
constexpr float kWidgetLabelRef = 150.f;
constexpr float kMinLabelScale = 0.5f;
constexpr float kMinWidgetLabelScale = 0.6f;

std::vector<ui::TextRun> bodyRuns(const core::Document& doc, const std::string& body,
                                  std::vector<ObjectId>* targets = nullptr);

// A note's text: one line per paragraph (no wrapping), scaled so that the
// longest line fills `avail`, but never larger than ~30% below the title of a
// note `noteWidth` wide.
struct NoteText {
    ui::TextBlock block;
    float scale = 1.f;
};
NoteText noteText(ui::Renderer& r, const core::Document& doc, const Object& o, float avail, float noteWidth) {
    NoteText t;
    t.block = ui::layoutRuns(r, bodyRuns(doc, o.body), TextStyle::Body, 1e7f);
    float width = 0.f;
    for (const ui::PlacedFragment& f : t.block.fragments) width = std::max(width, f.pos.x + f.width);
    t.scale = noteTextMaxScale(noteWidth);
    if (width > 0.f) t.scale = std::min(t.scale, avail / width);
    // Down to the steps the renderer rasterizes scaled text at (1/8), so the
    // words laid out here keep their spacing when drawn.
    t.scale = std::max(0.125f, std::floor(t.scale * 8.f) / 8.f);
    return t;
}

std::vector<ui::TextRun> bodyRuns(const core::Document& doc, const std::string& body,
                                  std::vector<ObjectId>* targets) {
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

bool CanvasScreen::isDayHost() const {
    const Object* o = app_.doc().find(id_);
    return o && o->kind == ObjectKind::Day;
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
            return {std::round(w * kCalendarWidthRatio), kHeaderH + static_cast<float>(widgets::calendarWeeks(o)) * kCalCell};
        case ObjectKind::MindMap: return mapShape(r, app_.doc(), o).size;
        case ObjectKind::Note: {
            if (resize_ && resize_->id == o.id) return resize_->size;
            if (o.size) return {o.size->w, o.size->h};
            // Not resized yet: as tall as its text (up to a few lines).
            const float lh = r.lineHeight(TextStyle::Body);
            float textH = lh;
            if (!o.body.empty()) {
                const NoteText t = noteText(r, app_.doc(), o, w - 2 * kNoteInset, w);
                textH = std::min(t.block.height * t.scale, kNoteMaxLines * lh);
            }
            return {w, std::max(96.f, kHeaderH + textH + kNoteInset)};
        }
        case ObjectKind::Task: return {w, kTaskCardH};
        case ObjectKind::Agenda: {
            const std::size_t n = core::agendaItems(app_.doc(), o.id, app_.doc().now()).size();
            const auto limit = static_cast<std::size_t>(widgets::agendaRows(o));
            const float rows = static_cast<float>(std::max<std::size_t>(1, std::min(n, limit)));
            return {w, kHeaderH + rows * kAgendaRowH + (n > limit ? 24.f : 0.f) + 10.f};
        }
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
        items_.push_back({id_, {0.f, -canvas::kGap - dh, s, dh}, true, true});
        items_.push_back({kStageId, {0.f, 0.f, s, s}, true});
    } else {
        // A day's hour axis takes the description card's place.
        const Vec2 ds = isDayHost() ? axisSize(r, *host)
                                    : Vec2{th::kWidgetWidth, descCard(r, *host, {0.f, 0.f, th::kWidgetWidth, 0.f}, false, false)};
        Rect rect{0.f, 0.f, ds.x, ds.y};
        if (host->descPosition) {
            rect.x = host->descPosition->x;
            rect.y = host->descPosition->y;
        } else {
            unplaced.push_back(0);
        }
        items_.push_back({id_, rect, false, true});  // the root: every widget stays connected to it
    }
    for (const Object* k : doc.children(id_)) {
        if (k->kind == ObjectKind::MindNode) continue;  // branches of the pinned map
        if (k->kind == ObjectKind::Week || k->kind == ObjectKind::Event) continue;  // own screen / on the axis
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
        // New widgets fill rows as wide as the screen (one column on a phone).
        const float rowWidth = std::max(content_.w - 2 * th::kPad, th::kWidgetWidth);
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
    // A day also shows the tasks dated on it without an hour (wherever they
    // are): placed anew each time above the axis, where the day is first
    // seen; never stored, not moved from here.
    if (isDayHost() && host->schedule && !items_.empty()) {
        const Rect axis = items_.front().rect;
        Vec2 target{axis.x + th::kWidgetWidth / 2, axis.y - canvas::kGap - kTaskCardH / 2};
        for (const Object* t : core::tasksOnDay(doc, host->schedule->startMs)) {
            if (!t->schedule->allDay || t->parent == id_ || t->id == id_) continue;
            const Vec2 size{th::kWidgetWidth, kTaskCardH};
            const Vec2 p = canvas::placeNear(items_, size, target);
            items_.push_back({t->id, {p.x, p.y, size.x, size.y}, true});
            target = {p.x + size.x / 2, p.y - canvas::kGap - size.y / 2};
        }
    }
    canvas::normalize(items_);
    if (!dragging()) persist(items_);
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
    resizeHandles_.clear();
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
            // Wider than the screen (e.g. laid out on a bigger one): zoom out to fit its width.
            const float vw = content_.w - 2 * th::kPad;
            if (b.w > vw && vw > 0.f) zoom_ = std::max(0.6f, vw / b.w);
            camera_ = {b.x, b.y};
        }
        cameraReady_ = true;
    }
    if (!dragging()) clampCamera();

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
                if (isDayHost()) drawAxis(r, *self, sr, !dragging());
                else descCard(r, *self, sr, true, !dragging());
            }
            continue;
        }
        const Object* o = app_.doc().find(shown[i].id);
        if (!o) continue;
        if (widgetDrag_ && i == widgetDrag_->index) {
            if (widgetDrag_->target.any() || widgetDrag_->zone != widgets::DropZone::None) continue;  // going elsewhere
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
        drawWidget(r, *o, sr, !dragging(), false);
    }
    if (widgetDrag_) {
        const Vec2 p = screenToView(widgetDrag_->finger) - widgetDrag_->grab;
        const Rect& c = widgetDrag_->preview[widgetDrag_->index].rect;
        drawInsertMarker(r, widgetDrag_->target, widgetDrag_->id);
        drawDropHighlight(r, widgetDrag_->target);
        ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);  // see-through: what is under it shows
        if (widgetDrag_->id == id_) {
            if (isDayHost()) drawAxis(faded, *self, {p.x, p.y, c.w, c.h}, false);
            else descCard(faded, *self, {p.x, p.y, c.w, c.h}, true, false);
        } else if (const Object* o = app_.doc().find(widgetDrag_->id)) {
            drawWidget(faded, *o, {p.x, p.y, c.w, c.h}, false, true);
        }
    }
    if (taskDrag_) {
        drawInsertMarker(r, taskDrag_->target, taskDrag_->task);
        drawDropHighlight(r, taskDrag_->target);
        if (const Object* t = app_.doc().find(taskDrag_->task)) {
            const Vec2 p = screenToView(taskDrag_->finger) - taskDrag_->grab;
            const Rect row{p.x, p.y, taskDrag_->size.x, taskDrag_->size.y};
            ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);  // see-through: what is under it shows
            if (taskDrag_->toCanvas) {  // shown as the card it becomes
                const Rect card{p.x, p.y, th::kWidgetWidth, kTaskCardH};
                drawTaskCard(faded, *t, card, false);
            } else {
                drawTaskRow(faded, *t, row, true);
            }
        }
    }
    if (thoughtDrag_ && thoughtDrag_->moved) {
        drawDropHighlight(r, thoughtDrag_->target);
        if (const Object* t = app_.doc().find(thoughtDrag_->id)) {  // the thought under the finger
            const Vec2 f = thoughtDrag_->finger;
            ui::AlphaRenderer faded(base, widgets::kDraggedOpacity);  // see-through: what is under it shows
            widgets::circle(faded, f, 16.f, th::kindColor(ObjectKind::MindNode));
            const std::string name = ui::ellipsize(base, widgets::titleOf(*t), TextStyle::Caption, 160.f);
            const Vec2 sz = base.measureText(name, TextStyle::Caption);
            const Rect pill{f.x - sz.x / 2 - 8.f, f.y + 22.f, sz.x + 16.f, sz.y + 4.f};
            faded.fillRoundedRect(pill, pill.h / 2, th::kSurface);
            faded.drawText(name, {pill.x + 8.f, pill.y + 2.f}, TextStyle::Caption, th::kText);
        }
    }
    base.popClip();

    // The start canvas has the switch to the week calendar.
    const bool home = id_ == core::kRootId && !app_.canGoBack();
    const Rect back = widgets::topBar(base, app_.doc(), id_, viewport, safe, app_.canGoBack(), home ? 150.f : 48.f);
    if (back.w > 0) hits_.push_back({Hit::Kind::Back, back, {}, {}});
    const Rect info{viewport.right() - safe.right - 52.f, viewport.y + safe.top + 6.f, 44.f, 44.f};
    widgets::infoButton(base, info);
    hits_.push_back({Hit::Kind::Info, info, id_, {}});
    if (home) hits_.push_back({Hit::Kind::Mode, widgets::modeButton(base, info.x - 4.f, info.center().y, true), {}, {}});

    if (dragging()) {
        const widgets::DropZone active =
            widgetDrag_ ? widgetDrag_->zone : (taskDrag_ ? taskDrag_->zone : thoughtDrag_->zone);
        const auto [what, from] = pullOutSubject();
        const bool canPull = !what.empty() && app_.outerHome(what, from).has_value();
        dragBar_ = widgets::dragBar(base, {viewport.x, viewport.y, viewport.w, top - viewport.y}, safe, active, canPull,
                                    canPull ? app_.pullOutLabel(what, from) : std::string());
    } else {
        dragBar_ = {};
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
        case ObjectKind::Note: drawNote(r, o, rect, interactive); break;
        case ObjectKind::Task: drawTaskCard(r, o, rect, interactive); break;
        case ObjectKind::Agenda: drawAgenda(r, o, rect, interactive); break;
        default: drawHeader(r, o, rect, {}); break;
    }
}

void CanvasScreen::drawHeader(ui::Renderer& r, const Object& o, const Rect& rect, std::string_view trailing,
                              float inset) {
    // No kind icon: what an element is shows in how it looks.
    const float cy = rect.y + kHeaderH / 2;
    const float tx = rect.x + inset;
    const float tw = trailing.empty() ? 0.f : r.measureText(trailing, TextStyle::Caption).x + 8.f;
    const std::string title = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, rect.right() - inset - tw - tx);
    r.drawText(title, {tx, cy - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold, th::kText);
    if (!trailing.empty())
        r.drawText(trailing, {rect.right() - inset - tw + 8.f, cy - r.lineHeight(TextStyle::Caption) / 2},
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

void CanvasScreen::drawAgenda(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    const core::Document& doc = app_.doc();
    const core::TimeMs now = doc.now();
    const auto items = core::agendaItems(doc, o.id, now);
    drawHeader(r, o, rect, items.empty() ? std::string() : std::to_string(items.size()));
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    float y = rect.y + kHeaderH;
    if (items.empty()) {
        r.drawText(ui::ellipsize(r, "Brak nadchodzących terminów", TextStyle::Body, rect.w - 28.f),
                   {rect.x + 14.f, y + kAgendaRowH / 2 - lh / 2}, TextStyle::Body, th::kTextMuted);
        return;
    }
    const std::size_t limit = static_cast<std::size_t>(widgets::agendaRows(o));
    const float whenW = 92.f;
    for (std::size_t i = 0; i < items.size() && i < limit; ++i, y += kAgendaRowH) {
        const Object& t = *items[i];
        const Rect row{rect.x + 6.f, y, rect.w - 12.f, kAgendaRowH};
        r.fillRect({row.x + 8.f, row.y, row.w - 16.f, 1.f}, th::kDivider);
        const bool late = t.kind == ObjectKind::Task && t.schedule->startMs < now;
        r.drawText(ui::ellipsize(r, widgets::whenLabel(*t.schedule, now), TextStyle::Caption, whenW - 6.f),
                   {row.x + 8.f, row.center().y - capH / 2}, TextStyle::Caption, late ? th::kDanger : th::kTextMuted);
        const float tx = row.x + 8.f + whenW;
        const std::string title = ui::ellipsize(r, widgets::titleOf(t), TextStyle::Body, row.right() - 8.f - tx);
        r.drawText(title, {tx, row.center().y - lh / 2}, TextStyle::Body, t.done ? th::kTextMuted : th::kText);
        if (t.done) r.fillRect({tx, row.center().y, r.measureText(title, TextStyle::Body).x, 1.5f}, th::kTextMuted);
        if (interactive) addHit(Hit::Kind::Open, row, t.id, o.id);
    }
    if (items.size() > limit)
        r.drawText("+ " + std::to_string(items.size() - limit) + " więcej", {rect.x + 14.f, y + 4.f},
                   TextStyle::Caption, th::kTextMuted);
}

// ---- a day's hour axis -------------------------------------------------------------------

CanvasScreen::AxisData CanvasScreen::axisData(const Object& day) {
    AxisData a;
    const core::Document& doc = app_.doc();
    a.day = day.schedule ? day.schedule->startMs : core::startOfLocalDay(doc.now());
    a.dayEnd = core::nextMidnight(a.day);
    // The past leaves the axis this long after it ended (24 h, the default: never).
    const Object* week = doc.week();
    const int fade = week ? widgets::fadeHours(*week) : 24;
    const core::TimeMs cutoff = fade >= 24 ? INT64_MIN : doc.now() - fade * core::kHourMs;
    const auto keep = [&](core::TimeMs end) { return end >= cutoff; };

    axisDevice_ = app_.deviceEvents(a.day, a.dayEnd);
    for (std::size_t i = 0; i < axisDevice_.size(); ++i) {
        const ui::DeviceEvent& e = axisDevice_[i];
        if (!keep(e.endMs)) continue;
        AxisData::Span s{e.startMs, e.endMs, e.title, e.color.a ? e.color : th::kTextMuted, {}, static_cast<int>(i),
                         e.allDay};
        (e.allDay ? a.allDay : a.timed).push_back(std::move(s));
    }
    for (const Object* e : doc.children(day.id)) {
        if (e->kind != ObjectKind::Event || !e->schedule || !keep(e->schedule->endMs)) continue;
        AxisData::Span s{e->schedule->startMs, e->schedule->endMs, widgets::titleOf(*e),
                         th::kindColor(ObjectKind::Event), e->id, -1, e->schedule->allDay};
        (s.allDay ? a.allDay : a.timed).push_back(std::move(s));
    }
    std::stable_sort(a.timed.begin(), a.timed.end(), [](const AxisData::Span& x, const AxisData::Span& y) {
        return x.start != y.start ? x.start < y.start : x.end > y.end;
    });
    for (const Object* t : core::tasksOnDay(doc, a.day))
        if (!t->schedule->allDay && keep(t->schedule->startMs)) a.tasks.push_back(t);
    return a;
}

Vec2 CanvasScreen::axisSize(ui::Renderer& r, const Object& day) {
    (void)r;
    const AxisData a = axisData(day);
    const float header = kHeaderH + static_cast<float>(a.allDay.size()) * kAllDayH;
    return {kLaneW + kAxisTaskGap + kAxisTaskW + 6.f, header + 2 * kAxisMargin + 24.f * kHourH};
}

void CanvasScreen::drawAxis(ui::Renderer& r, const Object& day, const Rect& rect, bool interactive) {
    const core::Document& doc = app_.doc();
    const AxisData a = axisData(day);
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    const core::TimeMs now = doc.now();
    const bool today = now >= a.day && now < a.dayEnd;
    const ObjectId wid = id_;  // long-pressing the axis moves it

    // Title, then the all-day items as bars.
    r.drawText(ui::ellipsize(r, widgets::titleOf(day), TextStyle::BodyBold, rect.w),
               {rect.x, rect.y + kHeaderH / 2 - lh / 2}, TextStyle::BodyBold, today ? th::kAccent : th::kText);
    float y = rect.y + kHeaderH;
    for (const AxisData::Span& s : a.allDay) {
        const Rect bar{rect.x, y, kLaneW - 8.f, kAllDayH - 6.f};
        r.fillRoundedRect(bar, bar.h / 2, s.color.withAlpha(50));
        r.fillRoundedRect({bar.x, bar.y, 5.f, bar.h}, 2.5f, s.color);
        r.drawText(ui::ellipsize(r, s.title, TextStyle::Caption, bar.w - 20.f), {bar.x + 12.f, bar.center().y - capH / 2},
                   TextStyle::Caption, th::kText);
        if (interactive) {
            if (s.device >= 0) {
                const std::size_t before = hits_.size();
                addHit(Hit::Kind::DeviceEvent, bar, {}, wid);
                if (hits_.size() > before) hits_.back().index = s.device;
            } else {
                addHit(Hit::Kind::Open, bar, s.id, wid);
            }
        }
        y += kAllDayH;
    }

    const float y0 = y + kAxisMargin, y1 = y0 + 24.f * kHourH;
    const float ax = rect.x + kLaneW + 4.f;  // the axis
    axisTop_ = y0;
    axisDay_ = a.day;
    axisDayEnd_ = a.dayEnd;
    const auto yAt = [&](core::TimeMs t) {
        const double f = static_cast<double>(t - a.day) / static_cast<double>(a.dayEnd - a.day);
        return y0 + static_cast<float>(std::clamp(f, 0.0, 1.0)) * 24.f * kHourH;
    };
    if (interactive) addHit(Hit::Kind::Axis, {rect.x, y0, ax - rect.x + 16.f, y1 - y0}, id_, wid);

    // The axis: a line with a dot at each end and a tick per hour.
    const ui::Color ink = th::kText;
    r.drawLine({ax, y0}, {ax, y1}, 2.f, ink);
    widgets::circle(r, {ax, y0}, 5.f, ink);
    widgets::circle(r, {ax, y1}, 5.f, ink);
    const core::LocalDate d = core::localDate(a.day);
    for (int h = 1; h < 24; ++h) {
        const float ty = yAt(core::localTime(d.year, d.month, d.day, h));
        r.drawLine({ax - 5.f, ty}, {ax + 11.f, ty}, 2.f, ink);
        r.drawTextScaled(std::to_string(h), {ax + 14.f, ty - capH * 0.6f / 2}, TextStyle::Caption, th::kTextMuted, 0.6f);
    }
    if (today) {
        const float ny = yAt(now);
        r.drawLine({rect.x + kLaneW - 30.f, ny}, {ax + 18.f, ny}, 2.f, th::kDanger);
        widgets::circle(r, {ax, ny}, 4.f, th::kDanger);
    }

    // Events: columns of overlapping ones, stepping left from the axis.
    struct Placed {
        const AxisData::Span* s;
        int col = 0;
        int cluster = 0;
        float ys = 0.f, ye = 0.f;
    };
    std::vector<Placed> placed;
    std::vector<core::TimeMs> colEnd;
    std::vector<int> clusterCols;
    core::TimeMs clusterEnd = INT64_MIN;
    for (const AxisData::Span& s : a.timed) {
        if (clusterCols.empty() || s.start >= clusterEnd) {  // a new group of overlapping events
            colEnd.clear();
            clusterCols.push_back(0);
            clusterEnd = s.end;
        } else {
            clusterEnd = std::max(clusterEnd, s.end);
        }
        int col = 0;
        while (col < static_cast<int>(colEnd.size()) && colEnd[static_cast<std::size_t>(col)] > s.start) ++col;
        if (col == static_cast<int>(colEnd.size())) colEnd.push_back(s.end);
        else colEnd[static_cast<std::size_t>(col)] = s.end;
        clusterCols.back() = std::max(clusterCols.back(), col + 1);
        const float ys = yAt(std::max(s.start, a.day));
        placed.push_back({&s, col, static_cast<int>(clusterCols.size()) - 1, ys,
                          std::max(yAt(std::min(std::max(s.end, s.start), a.dayEnd)), ys + 8.f)});
    }
    const auto hitFor = [&](const Placed& p, const Rect& area) {
        if (!interactive) return;
        if (p.s->device >= 0) {
            const std::size_t before = hits_.size();
            addHit(Hit::Kind::DeviceEvent, area, {}, wid);
            if (hits_.size() > before) hits_.back().index = p.s->device;
        } else {
            addHit(Hit::Kind::Open, area, p.s->id, wid);
        }
    };
    const auto hhmm = [](core::TimeMs t) {
        const std::string s = core::formatLocalDateTime(t);
        std::string out = s.substr(s.size() - 5);
        return out[0] == '0' ? out.substr(1) : out;  // 9:15
    };
    struct Flag {
        const Placed* p;
        Rect capsule;
        float left;  // the left edge of its group's capsules
    };
    std::vector<Flag> flags;
    const float laneLeft = rect.x, laneRight = ax - 8.f;
    for (const Placed& p : placed) {
        const AxisData::Span& s = *p.s;
        const std::string when = hhmm(s.start) + " · " + widgets::durationLabel(s.end - s.start);
        const bool alone = clusterCols[static_cast<std::size_t>(p.cluster)] == 1;
        const float innerW = laneRight - laneLeft - 20.f;
        // Wide and labelled inside when its texts fit; otherwise narrow, with a flag.
        const bool inside = alone && p.ye - p.ys >= lh + capH + 10.f &&
                            r.measureText(s.title, TextStyle::Body).x <= innerW &&
                            r.measureText(when, TextStyle::Caption).x <= innerW;
        if (inside) {
            const Rect cap{laneLeft, p.ys, laneRight - laneLeft, p.ye - p.ys};
            r.fillRoundedRect(cap, std::min(12.f, std::min(cap.w, cap.h) / 2.f), s.color.withAlpha(200));
            r.drawText(when, {cap.x + 10.f, cap.y + 4.f}, TextStyle::Caption, th::kSurface);
            r.drawText(s.title, {cap.x + 10.f, cap.y + 4.f + capH}, TextStyle::Body, th::kSurface);
            hitFor(p, cap);
            continue;
        }
        const float right = laneRight - static_cast<float>(p.col) * (kCapsuleW + 4.f);
        const Rect cap{right - kCapsuleW, p.ys, kCapsuleW, p.ye - p.ys};
        r.fillRoundedRect(cap, kCapsuleW / 2, s.color.withAlpha(210));
        hitFor(p, cap.inset(-4.f, 0.f));
        const int cols = clusterCols[static_cast<std::size_t>(p.cluster)];
        flags.push_back({&p, cap, laneRight - static_cast<float>(cols) * (kCapsuleW + 4.f) + 4.f});
    }
    // Flags: a line at the start, the time above it, the name and length below
    // (pushed down when the one above is still in the way).
    float freeY = -1e9f;
    for (const Flag& f : flags) {
        const AxisData::Span& s = *f.p->s;
        float ly = std::max(f.capsule.y, freeY + capH + 2.f);
        const float textRight = f.left - 6.f;
        const ui::Color c = th::kText;
        if (ly > f.capsule.y + 0.5f)
            r.drawLine({f.capsule.x, f.capsule.y}, {f.capsule.x - 6.f, ly}, 1.5f, c);
        r.drawLine({laneLeft, ly}, {ly > f.capsule.y + 0.5f ? f.capsule.x - 6.f : f.capsule.x, ly}, 1.5f, c);
        const std::string time = hhmm(s.start);
        const float tw = r.measureText(time, TextStyle::Caption).x;
        r.drawText(time, {textRight - tw, ly - capH - 1.f}, TextStyle::Caption, th::kText);
        const float textW = std::max(20.f, textRight - laneLeft);
        r.drawText(ui::ellipsize(r, s.title, TextStyle::Body, textW), {laneLeft, ly + 2.f}, TextStyle::Body, th::kText);
        const std::string dur = widgets::durationLabel(s.end - s.start);
        const float dw = r.measureText(dur, TextStyle::Caption).x;
        r.drawText(dur, {textRight - dw, ly + 2.f + lh}, TextStyle::Caption, th::kTextMuted);
        hitFor(*f.p, {laneLeft, ly - capH - 1.f, textRight - laneLeft, capH + 3.f + lh + capH});
        freeY = ly + 2.f + lh + capH;
    }

    // Tasks with an hour, on the right, joined to the axis at their time.
    const float tx = ax + kAxisTaskGap;
    float nextTop = -1e9f;
    for (const Object* t : a.tasks) {
        const float ty = yAt(t->schedule->startMs);
        const float top = std::max(ty - kAxisTaskH / 2, nextTop);
        const Rect card{tx, top, kAxisTaskW, kAxisTaskH};
        r.drawLine({ax, ty}, {card.x, card.center().y}, 1.5f, th::kText);
        widgets::circle(r, {ax, ty}, 3.5f, th::kText);
        r.fillRoundedRect(card.translated(0, 2), 12.f, th::kShadow);
        r.fillRoundedRect(card, 12.f, th::kSurface);
        const Rect box{card.x + 10.f, card.center().y - 10.f, 20.f, 20.f};
        widgets::checkbox(r, box, t->done, th::kindColor(ObjectKind::Task));
        const float x2 = box.right() + 8.f;
        const std::string title = ui::ellipsize(r, widgets::titleOf(*t), TextStyle::Body, card.right() - 8.f - x2);
        const float ty2 = card.center().y - (lh + capH) / 2;
        r.drawText(title, {x2, ty2}, TextStyle::Body, t->done ? th::kTextMuted : th::kText);
        if (t->done) r.fillRect({x2, ty2 + lh * 0.55f, r.measureText(title, TextStyle::Body).x, 1.5f}, th::kTextMuted);
        r.drawText(hhmm(t->schedule->startMs), {x2, ty2 + lh}, TextStyle::Caption, th::kTextMuted);
        if (interactive) {
            addHit(Hit::Kind::Open, card, t->id, wid);
            addHit(Hit::Kind::TaskDone, {card.x, card.y, 40.f, card.h}, t->id, wid);
        }
        nextTop = card.bottom() + 6.f;
    }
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
    drawHeader(r, o, rect, th::monthName(today.month));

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
    for (const Object* t : core::calendarTasks(app_.doc(), o.id)) {  // also of calendars above / chosen below
        events[core::startOfLocalDay(t->schedule->startMs)].push_back(t);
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

void CanvasScreen::drawNote(ui::Renderer& r, const Object& o, const Rect& rect, bool interactive) {
    // The title shrinks with a note made narrower than a widget.
    const float ts = noteTitleScale(rect.w);
    const float headerH = kHeaderH * ts;
    {
        const float maxW = (rect.w - 2 * kNoteInset) / ts;
        const std::string title = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, maxW);
        const float lineH = r.lineHeight(TextStyle::BodyBold) * ts;
        r.drawTextScaled(title, {rect.x + kNoteInset, rect.y + (headerH - lineH) / 2}, TextStyle::BodyBold, th::kText, ts);
    }
    const Rect text{rect.x + kNoteInset, rect.y + headerH, rect.w - 2 * kNoteInset,
                    std::max(0.f, rect.h - headerH - kNoteInset)};
    if (o.body.empty()) {
        r.pushClip(text);
        r.drawTextScaled("Pusta notatka", {text.x, text.y}, TextStyle::Body, th::kTextMuted, noteTextMaxScale(rect.w));
        r.popClip();
    } else {
        const NoteText t = noteText(r, app_.doc(), o, text.w, rect.w);
        // Taller than the note: the text scrolls inside.
        const float maxScroll = std::max(0.f, t.block.height * t.scale - text.h);
        float& scroll = listScroll_[o.id];
        scroll = std::clamp(scroll, 0.f, maxScroll);
        if (maxScroll > 0.f && interactive) listViews_.push_back({o.id, text, maxScroll});
        r.pushClip({text.x - 2.f, text.y, text.w + 4.f, text.h});
        ui::TransformRenderer scaled(r, {text.x, text.y - scroll}, t.scale);
        ui::drawTextBlock(scaled, t.block, {0.f, 0.f}, TextStyle::Body);
        r.popClip();
        if (maxScroll > 0.f) {  // scroll bar
            const float bh = std::max(16.f, text.h * text.h / (text.h + maxScroll));
            const float by = text.y + (text.h - bh) * (scroll / maxScroll);
            r.fillRoundedRect({rect.right() - 4.f, by, 2.5f, bh}, 1.25f, th::kTextMuted.withAlpha(120));
        }
    }
    if (interactive) {  // resize handle: two short diagonals in the corner
        const Vec2 c{rect.right() - 6.f, rect.bottom() - 6.f};
        const ui::Color hc = th::kTextMuted.withAlpha(160);
        r.drawLine({c.x - 12.f, c.y}, {c.x, c.y - 12.f}, 1.5f, hc);
        r.drawLine({c.x - 6.f, c.y}, {c.x, c.y - 6.f}, 1.5f, hc);
        resizeHandles_.emplace_back(o.id, Rect{rect.right() - kNoteHandle, rect.bottom() - kNoteHandle, kNoteHandle,
                                               kNoteHandle});
    }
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
        // "+ Nadzadanie" only on the most general task; elsewhere nesting changes by dragging.
        const bool superTask = o.id == core::kRootId;
        const std::string_view b = "+ Nadzadanie";
        const float aw = r.measureText(a, TextStyle::Caption).x + 20.f;
        const float bw = r.measureText(b, TextStyle::Caption).x + 20.f;
        const Rect pa{x + 14.f, y, aw, 30.f}, pb{pa.right() + 8.f, y, bw, 30.f};
        if (paint) {
            r.fillRoundedRect(pa, 15.f, th::kSurfaceAlt);
            widgets::centeredText(r, pa, a, TextStyle::Caption, th::kAccent);
            if (superTask) {
                r.fillRoundedRect(pb, 15.f, th::kSurfaceAlt);
                widgets::centeredText(r, pb, b, TextStyle::Caption, th::kAccent);
            }
            if (interactive) {
                addHit(Hit::Kind::Deadline, pa.inset(-2.f), o.id, wid);
                if (superTask) addHit(Hit::Kind::SuperTask, pb.inset(-2.f), o.id, wid);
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
            widgets::arrow(r, {rr.x + 18.f, rr.center().y}, outgoing, th::kTextMuted);
            const float removeW = 36.f, tx = rr.x + 32.f;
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

bool CanvasScreen::isAnimating() const { return dragging() || std::hypot(velocity_.x, velocity_.y) > 5.f; }

bool CanvasScreen::cancelDrag() {
    const bool had = dragging();
    widgetDrag_.reset();
    taskDrag_.reset();
    thoughtDrag_.reset();
    return had;
}

bool CanvasScreen::isInside(const ObjectId& id, const ObjectId& ancestor) const {
    for (const Object* o = app_.doc().find(id); o; o = app_.doc().find(o->parent)) {
        if (o->id == ancestor) return true;
        if (o->parent.empty()) break;
    }
    return false;
}

std::pair<ObjectId, ObjectId> CanvasScreen::pullOutSubject() const {
    // Widgets and rows come out of the open element; a thought, out of its parent thought.
    if (widgetDrag_ && widgetDrag_->id != id_) return {widgetDrag_->id, id_};
    if (taskDrag_) return {taskDrag_->task, id_};
    if (thoughtDrag_) {
        if (const Object* t = app_.doc().find(thoughtDrag_->id)) return {t->id, t->parent};
    }
    return {};
}

bool CanvasScreen::overElement(Vec2 v, const ObjectId& moving) const {
    for (const canvas::Item& it : items_)
        if (it.id != moving && toView(it.rect).contains(v)) return true;
    return false;
}

CanvasScreen::DropTarget CanvasScreen::dropTargetAt(Vec2 v, const ObjectId& moving) const {
    DropTarget t;
    const core::Document& doc = app_.doc();
    const Object* m = doc.find(moving);
    if (!m || moving == id_) return t;
    // Where it already is, or inside itself: neither a target nor refused.
    const auto neutral = [&](const ObjectId& c) { return c == m->parent || c == moving || isInside(c, moving); };
    const auto fits = [&](const ObjectId& c) {
        const Object* p = doc.find(c);
        return p && kindInside(m->kind, p->kind).has_value();
    };
    const auto into = [&](const ObjectId& c, const Rect& r) {
        if (neutral(c)) return;
        if (fits(c)) t.into = c;
        else t.refused = c;
        t.intoRect = r;
    };
    const auto intoCircle = [&](const ObjectId& c, Vec2 centre, float radius) {
        if (neutral(c)) return;
        if (fits(c)) t.into = c;
        else t.refused = c;
        t.intoCenter = centre;
        t.intoRadius = radius;
    };
    const bool isTask = m->kind == ObjectKind::Task;
    for (const ListArea& la : listAreas_) {
        if (!la.rect.contains(v)) continue;
        for (const TaskSlot& s : taskSlots_) {
            if (s.list != la.list || s.task == moving || !s.rect.contains(v)) continue;
            // A row takes anything inside its task; a task on the row's edge goes between rows.
            const float f = (v.y - s.rect.y) / s.rect.h;
            if (!isTask || (f > 0.3f && f < 0.7f)) {
                into(s.task, s.rect);
                return t;
            }
        }
        if (!isTask) {
            into(la.list, la.rect);  // a list holds tasks only
            return t;
        }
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
        if (!ds.rect.contains(v)) continue;
        if (isTask) {
            t.calendar = ds.calendar;
            t.day = ds.day;
        } else {
            into(ds.calendar, ds.rect);
        }
        return t;
    }
    if (isMindHost()) {
        if (const int i = stageNodeAt(v); i >= 0) {
            const fractal::Node& n = stageNodes_[static_cast<std::size_t>(i)];
            intoCircle(n.id, n.pos, std::max(n.radius + 6.f / zoom_, 14.f / zoom_));
            return t;
        }
    }
    // Anywhere else on an element (its header, a map's branches, a note...).
    for (const canvas::Item& it : items_) {
        if (it.fixed || it.id == id_ || it.id == moving) continue;
        const Rect r = toView(it.rect);
        if (!r.contains(v)) continue;
        const Object* o = doc.find(it.id);
        if (!o) return t;
        if (o->kind == ObjectKind::Calendar && isTask) {  // not on a day: today
            t.calendar = o->id;
            t.day = core::startOfLocalDay(doc.now());
            return t;
        }
        if (o->kind == ObjectKind::MindMap) {
            for (const MapCenter& mc : mapCenters_) {
                if (mc.map == o->id) {
                    intoCircle(o->id, mc.pos, mc.radius);
                    return t;
                }
            }
        }
        into(o->id, r);
        return t;
    }
    return t;
}

void CanvasScreen::drawDropHighlight(ui::Renderer& r, const DropTarget& t) {
    if (t.into.empty() && t.refused.empty()) return;
    const ui::Color c = t.into.empty() ? th::kDanger : th::kAccent;  // red: cannot go there
    if (t.intoRadius > 0.f) {
        widgets::circle(r, t.intoCenter, t.intoRadius + 8.f / zoom_, c.withAlpha(50));
        widgets::circle(r, t.intoCenter, t.intoRadius, c.withAlpha(90));
        return;
    }
    r.fillRoundedRect(t.intoRect.inset(-3.f), th::kRadius + 3.f, c.withAlpha(70));
    r.fillRoundedRect(t.intoRect.inset(1.f), th::kRadius - 1.f, c.withAlpha(40));
}

void CanvasScreen::updateDrag() {
    using widgets::DropZone;
    if (widgetDrag_) {
        WidgetDrag& d = *widgetDrag_;
        d.zone = dragBar_.at(d.finger);
        const Vec2 fv = screenToView(d.finger);
        const Vec2 wanted = toCanvas(fv - d.grab);
        d.preview = items_;
        d.target = d.zone == DropZone::None ? dropTargetAt(fv, d.id) : DropTarget{};
        // Over another element it goes inside: the others stay put (pushing them
        // would move the element away from under the finger).
        d.overElement = d.zone == DropZone::None && overElement(fv, d.id);
        if (d.index < d.preview.size() && !d.target.any() && !d.overElement) {
            d.preview[d.index].rect.x = wanted.x;
            d.preview[d.index].rect.y = wanted.y;
            canvas::drop(d.preview, d.index, wanted);
        }
    }
    if (taskDrag_) {
        TaskDrag& d = *taskDrag_;
        d.zone = dragBar_.at(d.finger);
        d.target = {};
        d.toCanvas = false;
        if (d.zone != DropZone::None) return;
        const Vec2 fv = screenToView(d.finger);
        d.target = dropTargetAt(fv, d.task);
        if (d.target.any() || !d.target.refused.empty() || isMindHost() || !content_.contains(d.finger)) return;
        // Over free canvas (not on a widget): the task becomes a card here.
        const Vec2 c = toCanvas(fv);
        d.toCanvas = std::none_of(items_.begin(), items_.end(), [&](const canvas::Item& it) { return it.rect.contains(c); });
    }
    if (thoughtDrag_) {
        ThoughtDrag& d = *thoughtDrag_;
        d.zone = d.moved ? dragBar_.at(d.finger) : DropZone::None;
        d.target = d.moved && d.zone == DropZone::None ? dropTargetAt(screenToView(d.finger), d.id) : DropTarget{};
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
    if (d.zone != widgets::DropZone::None) {
        if (d.id == id_) return;  // the description card stays
        if (d.zone == widgets::DropZone::Trash) app_.removeObject(d.id);
        else app_.pullOut(d.id, id_);
        return;
    }
    if (!d.target.into.empty()) {
        app_.moveInto(d.id, d.target.into);
        return;
    }
    if (!d.target.refused.empty()) {
        app_.moveInto(d.id, d.target.refused);  // says why it cannot go there
        return;
    }
    if (d.overElement && !d.target.any()) return;  // over its own container or the description card: stays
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
    if (d.zone == widgets::DropZone::Trash) {
        app_.removeObject(d.task);
        return;
    }
    if (d.zone == widgets::DropZone::PullOut) {
        app_.pullOut(d.task, id_);
        return;
    }
    if (!d.target.into.empty()) {
        app_.moveInto(d.task, d.target.into);
        return;
    }
    if (!d.target.refused.empty()) {
        app_.moveInto(d.task, d.target.refused);  // says why it cannot go there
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

void CanvasScreen::finishThoughtDrag(const ThoughtDrag& d) {
    const Object* t = app_.doc().find(d.id);
    if (!t) return;
    if (!d.moved) {  // a long press without moving: the thought's actions
        showThoughtActions(d.id, false);
        return;
    }
    switch (d.zone) {
        case widgets::DropZone::Trash: app_.removeObject(d.id); return;
        case widgets::DropZone::PullOut: app_.pullOut(d.id, t->parent); return;
        case widgets::DropZone::None: break;
    }
    if (!d.target.into.empty()) app_.moveInto(d.id, d.target.into);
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
                case Hit::Kind::Mode: app_.showWeek(true); return;
                case Hit::Kind::Axis: {
                    // An event at the tapped time (to a quarter of an hour).
                    const float hours = (screenToView(g.pos).y - axisTop_) / kHourH;
                    const float q = std::clamp(std::floor(hours * 4.f), 0.f, 95.f);
                    const auto frac = static_cast<double>(q) / 96.0;
                    app_.createDayEvent(axisDay_ + static_cast<core::TimeMs>(frac * static_cast<double>(axisDayEnd_ - axisDay_)));
                    break;
                }
                case Hit::Kind::DeviceEvent:
                    if (hit->index >= 0 && hit->index < static_cast<int>(axisDevice_.size())) {
                        const ui::DeviceEvent& e = axisDevice_[static_cast<std::size_t>(hit->index)];
                        std::string text = e.title;
                        if (!e.allDay)
                            text += ", " + core::formatLocalDateTime(e.startMs).substr(11) + "–" +
                                    core::formatLocalDateTime(e.endMs).substr(11);
                        if (!e.calendar.empty()) text += " · " + e.calendar;
                        app_.showMessage(text);
                    }
                    break;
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
                const int i = stageNodeAt(screenToView(g.pos));
                if (i == 0) showThoughtActions(id_, true);
                if (i > 0) {  // carry the thought (released in place: its actions)
                    ThoughtDrag d;
                    d.id = stageNodes_[static_cast<std::size_t>(i)].id;
                    d.finger = d.start = g.pos;
                    thoughtDrag_ = d;
                }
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
            if (thoughtDrag_) track(thoughtDrag_->finger, thoughtDrag_->start, thoughtDrag_->moved);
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
            if (thoughtDrag_) {
                thoughtDrag_->finger = g.pos;
                updateDrag();
                const ThoughtDrag d = *thoughtDrag_;
                thoughtDrag_.reset();
                finishThoughtDrag(d);
            }
            break;
        case Gesture::Type::Pan: {
            if (dragging() || pinching_) break;
            if (!panning_) {
                // A pan that starts on a note's corner resizes it; on a scrolling list or note, scrolls it.
                panning_ = true;
                panList_.clear();
                const Vec2 startView = screenToView(g.pos - g.delta);
                for (const auto& [note, handle] : resizeHandles_) {
                    if (!handle.inset(-6.f).contains(startView)) continue;
                    for (const canvas::Item& it : items_)
                        if (it.id == note) resize_ = Resize{note, {it.rect.w, it.rect.h}};
                }
                if (!resize_) {
                    for (const ListView& lv : listViews_)
                        if (lv.rows.contains(startView)) panList_ = lv.list;
                }
            }
            if (resize_) {
                resize_->size = resize_->size + g.delta * (1.f / zoom_);
                resize_->size.x = std::clamp(resize_->size.x, kNoteMinW, 1600.f);
                resize_->size.y = std::clamp(resize_->size.y, kNoteMinH, 2400.f);
                break;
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
            if (resize_) {
                const Resize rs = *resize_;
                resize_.reset();
                (void)doc.setSize(rs.id, core::Size{std::round(rs.size.x), std::round(rs.size.y)});
                panning_ = false;
                break;
            }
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
            resize_.reset();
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
    const Vec2 fingerNow = widgetDrag_ ? widgetDrag_->finger : (taskDrag_ ? taskDrag_->finger : Vec2{});
    if (moved && fingerNow.y >= content_.y) {  // not while over the drop bar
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
