#include "drugie/app/TimelineScreen.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>

#include "drugie/app/App.hpp"
#include "drugie/app/CanvasScreen.hpp"
#include "drugie/app/Overlays.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/AlphaRenderer.hpp"
#include "drugie/ui/TextLayout.hpp"
#include "drugie/ui/TransformRenderer.hpp"

namespace drugie::app {

using core::Object;
using core::ObjectId;
using core::ObjectKind;
using core::TimeMs;
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
using ui::Vec2;
using Mode = core::TimelinePlace::Mode;
namespace th = theme;

namespace {
constexpr float kCardGap = 12.f;
constexpr float kLaneW = 170.f;       // events and their flags, left of the axis
constexpr float kAxisGap = 30.f;      // axis to the elements (room for their checkboxes)
constexpr float kAllDayH = 26.f;
constexpr float kDayLabelH = 34.f;
constexpr float kRubber = 0.45f;      // how far the view follows a pull past a day's edge
constexpr float kNowButtonR = 24.f;
constexpr float kTopRoom = 10.f;      // shown above a day's start
constexpr float kBottomRoom = 64.f;   // shown below a day's end (the next day's name peeks in)

std::string hhmm(TimeMs t) {
    const std::string s = core::formatLocalDateTime(t);
    std::string out = s.substr(s.size() - 5);
    return out[0] == '0' ? out.substr(1) : out;  // 9:15
}

TimeMs roundQuarter(TimeMs t) {
    const TimeMs q = 15 * core::kMinuteMs;
    const TimeMs d = core::startOfLocalDay(t);
    return d + ((t - d + q / 2) / q) * q;
}

// "Pt 11.12"
std::string shortDay(TimeMs dayStart) {
    const core::LocalDate d = core::localDate(dayStart);
    char buf[16];
    std::snprintf(buf, sizeof buf, " %d.%02d", d.day, d.month);
    return std::string(th::weekdayShort(core::weekdayMondayFirst(d.year, d.month, d.day))) + buf;
}

}  // namespace

TimelineScreen::TimelineScreen(App& app, ObjectId id)
    : Screen(app, std::move(id)),
      canvas_(std::make_unique<CanvasScreen>(app, id_)),
      nowCanvas_(std::make_unique<CanvasScreen>(app, id_)) {
    CanvasScreen::Bounded b;
    b.size = {kNowCanvasW, 24.f * kHourH};
    b.leftInset = kFoldedW;
    b.members = [this] { return nowMembers(); };
    b.onFab = [this] { newFromNow(std::max(0.f, nowCanvas_->visibleCanvas().y + 20.f)); };
    b.onLeave = [this](int dir) { fold(dir); };
    b.onLeaveSide = [this](int dir) {
        if (dir < 0) fold(0);  // dragged back to the right past its left edge: put down again
    };
    nowCanvas_->setBounded(std::move(b));
}

std::vector<const Object*> TimelineScreen::nowMembers() {
    // What moves with the present stands on today's canvas; an overdue task says so on its card.
    refreshToday();
    std::vector<const Object*> out;
    nowCanvas_->cardNotes.clear();
    for (const core::TimelinePlace& p : core::timelinePlaces(app_.doc(), nowMs_)) {
        if (p.mode != Mode::Following) continue;
        out.push_back(p.object);
        if (p.overdue && p.object->schedule)
            nowCanvas_->cardNotes[p.object->id] = {"zaległe · " + widgets::whenLabel(*p.object->schedule, nowMs_), th::kDanger};
    }
    return out;
}

float TimelineScreen::canvasZoom() const { return nowCanvas_->zoom(); }

void TimelineScreen::unfold() {
    slid_ = true;
    slideDrawn_ = false;
    drag_.reset();
    refreshToday();
    // The canvas over the view where the sheet ends up, at the same scale.
    const Rect to = sheetRect(1.f);
    const float m = CanvasScreen::kBoundedMargin * zoom_;
    nowCanvas_->placeAt(zoom_, {to.x + m, to.y + m});
}

void TimelineScreen::fold(int dir) {
    slid_ = false;
    refreshToday();
    if (dir != 0) {  // out of the present, into the past or the future
        inNow_ = true;
        top_ = dir < 0 ? nowLo() : nowHi();
        leaveNow(dir);
    }
}

float TimelineScreen::foldedRight() const { return viewport_.x + safe_.left + kFoldedW; }

float TimelineScreen::sheetRestX() const {
    // Right of the axis, past the dated tasks (drawn smaller); a strip of it always in view.
    const float rest = toScreen(Rect{x0_ + kDatedScale * th::kWidgetWidth + 24.f - camX_, 0.f, 0.f, 0.f}).x;
    return std::min(rest, content_.right() - 56.f);
}

Rect TimelineScreen::sheetRect(float s) const {
    // Over the view it lies where the canvas shows it: a margin right of the folded axis,
    // its top at now (but not below the top of the screen's margin).
    const float nowY = toScreen(Rect{0.f, canvasTopY(), 0.f, 0.f}).y;
    const float overX = foldedRight() + th::kPad;
    const float overY = std::min(nowY, viewport_.y + safe_.top + th::kPad);
    const float m = 2.f * CanvasScreen::kBoundedMargin;
    return {sheetRestX() + (overX - sheetRestX()) * s, nowY + (overY - nowY) * s, (kNowCanvasW + m) * zoom_,
            (24.f * kHourH + m) * zoom_};
}

void TimelineScreen::drawSheet(ui::Renderer& r) {
    // Today's canvas lying on the view like a sheet on a table: a thin, soft shadow, what is on it.
    const Rect sh = sheetRect(slide_);
    const float rad = 24.f * zoom_;
    r.fillRoundedRect(sh.translated(-1.f, 2.f).inset(-2.f), rad + 2.f, th::kShadow.withAlpha(18));  // a thin, soft shadow
    r.fillRoundedRect(sh.translated(-0.5f, 1.f).inset(-1.f), rad + 1.f, th::kShadow.withAlpha(34));
    r.fillRoundedRect(sh.inset(-1.f), rad + 1.f, th::kPresent.withAlpha(70));
    r.fillRoundedRect(sh, rad, th::kPresentBand);
    const Rect visible = sh.intersection(content_);
    if (visible.w <= 0.f || visible.h <= 0.f) return;
    r.pushClip(visible);
    const float m = CanvasScreen::kBoundedMargin * zoom_;
    ui::TransformRenderer on(r, {sh.x + m, sh.y + m}, zoom_);
    for (const canvas::Item& it : nowCanvas_->layoutFor(r))
        if (const Object* o = app_.doc().find(it.id)) nowCanvas_->drawEmbedded(on, *o, it.rect, false, false);
    r.popClip();
    Hit h{Hit::Kind::Sheet, visible, {}};
    h.screen = true;
    addHit(h);
}

void TimelineScreen::drawFoldedAxis(ui::Renderer& r) {
    // The axis folded to a strip on the left: today's canvas from now (top) to a
    // day later (bottom): the pink rest of today with its dot, the break, the next
    // day; the part of the canvas in view is marked. Zooming the canvas leaves it be.
    const Rect strip{viewport_.x, viewport_.y, safe_.left + kFoldedW, viewport_.h};
    r.fillRect(strip, th::kSurface);
    r.fillRect({strip.right() - 1.f, strip.y, 1.f, strip.h}, th::kDivider);
    const float x = strip.right() - kFoldedW / 2;
    // In the corner above it: today and its all-day events, small enough for the strip.
    const float cx0 = strip.x + safe_.left + 4.f, cw = kFoldedW - 8.f;
    const float capH = r.lineHeight(TextStyle::Caption);
    float cy = viewport_.y + safe_.top + 8.f;
    {
        const std::string label = shortDay(todayStart_);
        const Vec2 sz = r.measureText(label, TextStyle::BodyBold);
        const float sc = std::min(0.8f, (cw - 8.f) / std::max(1.f, sz.x));
        const Rect pill{cx0, cy, cw, sz.y * sc + 8.f};
        r.fillRoundedRect(pill.translated(0, 1), pill.h / 2, th::kShadow);
        r.fillRoundedRect(pill, pill.h / 2, th::kPresentBand);
        r.drawTextScaled(label, {pill.center().x - sz.x * sc / 2, pill.y + 4.f}, TextStyle::BodyBold, th::kPresentDeep, sc);
        cy = pill.bottom() + 4.f;
    }
    {
        const float sc = 0.7f;
        int shown = 0, more = 0;
        for (const Span& s : spansOf(todayStart_)) {
            if (!s.allDay) continue;
            if (shown == 3) {
                ++more;
                continue;
            }
            const std::string title = ui::ellipsize(r, s.title, TextStyle::Caption, (cw - 10.f) / sc);
            const Rect chip{cx0, cy, cw, capH * sc + 6.f};
            r.fillRoundedRect(chip.translated(0, 1), 5.f, th::kShadow);
            r.fillRoundedRect(chip, 5.f, th::kSurface);
            r.fillRoundedRect({chip.x + 2.f, chip.y + 3.f, 3.f, chip.h - 6.f}, 1.5f, s.color);
            r.drawTextScaled(title, {chip.x + 7.f, chip.y + 3.f}, TextStyle::Caption, th::kText, sc);
            cy = chip.bottom() + 3.f;
            ++shown;
        }
        if (more > 0)
            r.drawTextScaled("+" + std::to_string(more), {cx0 + 4.f, cy}, TextStyle::Caption, th::kTextMuted, sc);
        if (more > 0) cy += capH * sc + 3.f;
    }
    const float y0 = std::max(viewport_.y + safe_.top + 44.f, cy + 32.f), y1 = viewport_.bottom() - safe_.bottom - 36.f;
    const float len = y1 - y0;
    const double day = 24.0 * core::kHourMs;
    const float pinkEnd = y0 + len * static_cast<float>(std::clamp(static_cast<double>(todayEnd_ - nowMs_) / day, 0.0, 1.0));
    const Rect vis = nowCanvas_->visibleCanvas();
    const float h = 24.f * kHourH;
    const float va = y0 + len * std::clamp(vis.y / h, 0.f, 1.f), vb = y0 + len * std::clamp((vis.y + vis.h) / h, 0.f, 1.f);
    r.fillRoundedRect({strip.x + safe_.left + 4.f, va, kFoldedW - 8.f, std::max(8.f, vb - va)}, 8.f, th::kAccent.withAlpha(28));
    r.drawLine({x, y0 - 24.f}, {x, y0}, 2.f, th::kPastInk.withAlpha(150));  // a bit of the past
    r.fillRoundedRect({x - 6.f, y0 - 6.f, 12.f, pinkEnd - y0 + 12.f}, 6.f, th::kPresent.withAlpha(36));
    r.fillRoundedRect({x - 2.5f, y0, 5.f, pinkEnd - y0}, 2.5f, th::kPresent);
    widgets::circle(r, {x, pinkEnd}, 6.f, th::kPresent);
    widgets::circle(r, {x, y1}, 5.f, th::kTextMuted);  // the next day starts at the canvas's bottom edge
    // The rest of today's events as thin bars left of it (the phone's, the app's, the timetables').
    {
        const auto yAt = [&](TimeMs t) {
            return y0 + len * static_cast<float>(std::clamp(static_cast<double>(t - nowMs_) / day, 0.0, 1.0));
        };
        const float barX = strip.x + safe_.left + 8.f;
        std::vector<float> colEnd;  // overlapping ones side by side
        for (const Span& s : spansOf(todayStart_)) {
            if (s.allDay || std::max(s.end, s.start) <= nowMs_) continue;
            const float a = yAt(std::max(s.start, nowMs_)), b = std::max(yAt(std::min(s.end, todayEnd_)), a + 4.f);
            std::size_t col = 0;
            while (col < colEnd.size() && colEnd[col] > a) ++col;
            if (col == colEnd.size()) colEnd.push_back(b);
            else colEnd[col] = b;
            if (col > 2) continue;
            r.fillRoundedRect({barX + static_cast<float>(col) * 6.f, a, 4.f, b - a}, 2.f, s.color.withAlpha(210));
        }
    }
    r.drawLine({x, y1}, {x, y1 + 24.f}, 2.f, th::kFutureInk.withAlpha(170));
    const core::LocalDate base = core::localDate(nowMs_);
    for (int hr = 1; hr < 48; ++hr) {  // every three hours on the pink part
        const TimeMs t = core::localTime(base.year, base.month, base.day, hr);
        if (t <= nowMs_ || t >= todayEnd_) continue;
        const int hour = static_cast<int>(((t - core::startOfLocalDay(t)) / core::kHourMs) % 24);
        if (hour % 3) continue;
        const float ty = y0 + len * static_cast<float>(static_cast<double>(t - nowMs_) / day);
        r.drawLine({x + 4.f, ty}, {x + 9.f, ty}, 1.5f, th::kPresentDeep);
        r.drawTextScaled(std::to_string(hour), {x + 11.f, ty - capH * 0.6f / 2}, TextStyle::Caption, th::kPresentDeep, 0.6f);
    }
    const std::string now = hhmm(nowMs_);
    const float nw = r.measureText(now, TextStyle::Caption).x * 0.8f;
    const Rect pill{x - nw / 2 - 6.f, y0 - capH * 0.8f - 14.f, nw + 12.f, capH * 0.8f + 6.f};
    r.fillRoundedRect(pill, pill.h / 2, th::kPresent);
    r.drawTextScaled(now, {pill.x + 6.f, pill.y + 3.f}, TextStyle::Caption, th::kSurface, 0.8f);
    widgets::circle(r, {x, y0}, 6.f, th::kPresent);
    widgets::circle(r, {x, y0}, 2.5f, th::kSurface);
}


bool TimelineScreen::handleBack() {
    if (!slid_) return false;
    fold(0);
    return true;
}

void TimelineScreen::newFromNow(float yo) {
    App& app = app_;
    const TimeMs now = app_.doc().now();
    const TimeMs next = roundQuarter(now + 7 * core::kMinuteMs + 30'000);
    std::vector<Action> actions;
    for (ObjectKind k : {ObjectKind::Task, ObjectKind::Note, ObjectKind::TaskList, ObjectKind::Calendar,
                         ObjectKind::MindMap, ObjectKind::Agenda})
        actions.push_back({std::string(core::kindDisplayName(k)), [&app, k, now, yo] { app.createOnTimeline(k, now, 0.f, yo); }});
    actions.push_back({"Wydarzenie", [&app, next] { app.createTimelineEvent(next); }});
    app.showActions("Nowe od teraz", std::move(actions));
}

TimelineScreen::~TimelineScreen() = default;

// ---- time and position ---------------------------------------------------------------------

int TimelineScreen::dayHour() const { return core::dayStartHourOf(app_.doc()); }
TimeMs TimelineScreen::dayEnd(TimeMs dayStart) const { return core::timelineNextDay(dayStart, dayHour()); }
double TimelineScreen::msPerDp() const { return static_cast<double>(core::kHourMs) / kHourH; }

void TimelineScreen::refreshToday() {
    nowMs_ = app_.doc().now();
    todayStart_ = core::timelineDayStart(nowMs_, dayHour());
    todayEnd_ = dayEnd(todayStart_);
}

double TimelineScreen::uOf(TimeMs t) const {
    double u = static_cast<double>(t) / msPerDp();
    if (t >= todayEnd_) u += static_cast<double>(nowMs_ - todayStart_) / msPerDp();  // today's break
    return u;
}

float TimelineScreen::yOf(TimeMs t) const { return content_.y + static_cast<float>(uOf(t) - top_); }

TimeMs TimelineScreen::timeAt(float y) const {
    const double u = top_ + static_cast<double>(y - content_.y);
    const double end = static_cast<double>(todayEnd_) / msPerDp();
    if (u < end) return static_cast<TimeMs>(u * msPerDp());
    const double gap = static_cast<double>(nowMs_ - todayStart_) / msPerDp();
    if (u < end + gap) return todayEnd_;  // in the break
    return static_cast<TimeMs>((u - gap) * msPerDp());
}

float TimelineScreen::canvasTopY() const { return yOf(nowMs_); }
float TimelineScreen::canvasBottomY() const { return yOf(todayEnd_); }
float TimelineScreen::pinkEndY() const {
    return canvasTopY() + static_cast<float>(static_cast<double>(todayEnd_ - nowMs_) / msPerDp());
}
bool TimelineScreen::inCanvas(float y) const { return y >= canvasTopY() && y <= canvasBottomY(); }

Vec2 TimelineScreen::toView(Vec2 s) const {
    return {content_.x + (s.x - content_.x) / zoom_, content_.y + (s.y - content_.y) / zoom_};
}

Rect TimelineScreen::toScreen(const Rect& v) const {
    return {content_.x + (v.x - content_.x) * zoom_, content_.y + (v.y - content_.y) * zoom_, v.w * zoom_, v.h * zoom_};
}

float TimelineScreen::viewH() const { return content_.h / zoom_; }
float TimelineScreen::visibleViewH() const { return (content_.h - safe_.bottom) / zoom_; }

void TimelineScreen::zoomAt(Vec2 screen, float factor) {
    const float z = std::clamp(zoom_ * factor, kMinZoom, kMaxZoom);
    if (z == zoom_) return;
    // The time and place under the fingers stay there.
    const Vec2 before = toView(screen);
    const double u = top_ + static_cast<double>(before.y - content_.y);
    const float x = before.x + camX_;
    zoom_ = z;
    const Vec2 after = toView(screen);
    top_ = u - static_cast<double>(after.y - content_.y);
    camX_ = std::max(0.f, x - after.x);
    animating_ = false;
    velocity_ = 0.f;
    if (!panning_ && inNow_) top_ = std::clamp(top_, nowLo(), nowHi());
}

TimelineScreen::Zone TimelineScreen::zoneOf(TimeMs t) const {
    const TimeMs now = app_.doc().now();
    if (t < now) return Zone::Past;
    if (t < dayEnd(core::timelineDayStart(now, dayHour()))) return Zone::Present;
    return Zone::Future;
}

float TimelineScreen::opacity(Zone z) const {
    switch (z) {
        case Zone::Past: return 0.5f;
        case Zone::Present: return 1.f;
        case Zone::Future: return 0.78f;
    }
    return 1.f;
}

double TimelineScreen::nowLo() const { return uOf(nowMs_) - 1.5 * kHourH; }

double TimelineScreen::nowHi() const {
    // Down to today's canvas's bottom edge (above the system's bottom bar).
    return std::max(nowLo(), uOf(todayEnd_) + kBottomRoom - visibleViewH());
}

TimeMs TimelineScreen::shownDay() const {
    return core::timelineDayStart(timeAt(content_.y + viewH() / 2), dayHour());
}

void TimelineScreen::animateTo(double top) {
    target_ = inNow_ ? std::clamp(top, nowLo(), nowHi()) : top;
    animating_ = true;
    velocity_ = 0.f;
}

void TimelineScreen::showNow() {
    refreshToday();
    inNow_ = true;
    animateTo(nowLo());
}

void TimelineScreen::jumpTo(TimeMs dayStart) {
    refreshToday();
    if (dayStart == todayStart_) return showNow();
    inNow_ = false;
    animateTo(uOf(dayStart) - kTopRoom);
}

void TimelineScreen::leaveNow(int dir) {
    inNow_ = false;  // free from here on: the next day from its start, or the past up to now
    animateTo(dir > 0 ? std::max(top_, uOf(todayEnd_) - kTopRoom)
                      : std::min(top_, uOf(nowMs_) - static_cast<double>(visibleViewH()) + kBottomRoom));
}

// ---- what is on a day's lane ---------------------------------------------------------------

std::vector<TimelineScreen::Span> TimelineScreen::spansOf(TimeMs day) {
    const core::Document& doc = app_.doc();
    std::vector<Span> out;
    const TimeMs end = dayEnd(day);
    // All-day items belong to their date (midnight to midnight), the rest to the day's hours.
    const core::LocalDate ld = core::localDate(day);
    const TimeMs mid = core::localTime(ld.year, ld.month, ld.day);
    const TimeMs midEnd = core::localTime(ld.year, ld.month, ld.day + 1);
    const Object* timeline = doc.timeline();
    const int fade = timeline ? widgets::fadeHours(*timeline) : 24;
    const TimeMs cutoff = fade >= 24 ? INT64_MIN : doc.now() - fade * core::kHourMs;
    const auto keep = [&](TimeMs s, TimeMs e, bool allDay) {
        if (std::max(e, s) < cutoff) return false;
        if (allDay) return s < midEnd && std::max(e, s + 1) > mid;
        return s < end && std::max(e, s + 1) > day;
    };
    for (const ui::DeviceEvent& e : app_.deviceEvents(std::min(mid, day), end)) {
        if (!keep(e.startMs, e.endMs, e.allDay)) continue;
        out.push_back({e.startMs, e.endMs, e.title, e.color.a ? e.color : th::kTextMuted, {},
                       static_cast<int>(device_.size()), e.allDay});
        device_.push_back(e);
    }
    if (timeline) {
        for (const Object* k : doc.children(timeline->id)) {
            if (k->kind != ObjectKind::Event || !k->schedule) continue;
            const core::Schedule& s = *k->schedule;
            if (!keep(s.startMs, s.endMs, s.allDay)) continue;
            out.push_back({s.startMs, s.endMs, widgets::titleOf(*k), th::kindColor(ObjectKind::Event), k->id, -1,
                           s.allDay});
        }
    }
    // The active timetables' events, repeated.
    for (const core::Occurrence& oc : core::timetableOccurrences(doc, day, end)) {
        if (oc.item->kind != ObjectKind::Event || !keep(oc.start, oc.end, false)) continue;
        out.push_back({oc.start, oc.end, widgets::titleOf(*oc.item), th::kindColor(ObjectKind::Timetable), oc.item->id});
    }
    std::stable_sort(out.begin(), out.end(), [](const Span& a, const Span& b) {
        if (a.allDay != b.allDay) return a.allDay;
        return a.start != b.start ? a.start < b.start : a.end > b.end;
    });
    return out;
}

// ---- drawing ------------------------------------------------------------------------------

void TimelineScreen::addHit(Hit h) {
    if (!h.screen && h.kind != Hit::Kind::Info && h.kind != Hit::Kind::Fab && h.kind != Hit::Kind::Now &&
        h.kind != Hit::Kind::Month) {
        h.rect = toScreen(h.rect).intersection(content_);
        if (h.rect.w <= 0 || h.rect.h <= 0) return;
    }
    hits_.push_back(std::move(h));
}

std::optional<TimelineScreen::Hit> TimelineScreen::hitAt(Vec2 p) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
        if (it->rect.contains(p)) return *it;
    return std::nullopt;
}

void TimelineScreen::drawBands(ui::Renderer& r) {
    const TimeMs now = app_.doc().now();
    const float bottom = content_.y + viewH(), w = content_.w / zoom_;
    (void)now;
    const float ny = std::clamp(canvasTopY(), content_.y, bottom);
    const float ey = std::clamp(canvasBottomY(), content_.y, bottom);  // today's canvas is the present
    r.fillRect({content_.x, content_.y, w, ny - content_.y}, th::kPastBand);
    r.fillRect({content_.x, ny, w, ey - ny}, th::kPresentBand);
    r.fillRect({content_.x, ey, w, bottom - ey}, th::kFutureBand);
}

void TimelineScreen::drawAxis(ui::Renderer& r) {
    const TimeMs now = app_.doc().now();
    const float x = ax_ - camX_;
    const float y0 = content_.y, y1 = content_.y + viewH();
    // Fewer numbers when zoomed far out.
    const float hourOnScreen = kHourH * zoom_;
    const int step = hourOnScreen >= 28.f ? 1 : (hourOnScreen >= 14.f ? 3 : 6);
    const float ny = canvasTopY();
    const float ey = pinkEndY();          // today's axis ends here (a pink dot)...
    const float nextY = canvasBottomY();  // ...and the next day starts at the canvas's bottom edge
    const ui::Color past = th::kPastInk.withAlpha(150), future = th::kFutureInk.withAlpha(170);
    // Past and future: a thin soft line; the present: a wide pink one with a glow.
    if (ny > y0) r.drawLine({x, y0}, {x, std::min(ny, y1)}, 2.f, past);
    if (nextY < y1) r.drawLine({x, std::max(nextY, y0)}, {x, y1}, 2.f, future);
    if (ey > y0 && ny < y1) {
        const float a = std::max(ny, y0), b = std::min(ey, y1);
        r.fillRoundedRect({x - 7.f, a - 7.f, 14.f, b - a + 14.f}, 7.f, th::kPresent.withAlpha(36));
        r.fillRoundedRect({x - 2.5f, a, 5.f, b - a}, 2.5f, th::kPresent);
    }
    if (ey >= y0 - 8.f && ey <= y1 + 8.f) widgets::circle(r, {x, ey}, 6.f, th::kPresent);
    // A short tick and a small number every hour.
    const float capH = r.lineHeight(TextStyle::Caption);
    const TimeMs t0 = timeAt(y0) - core::kHourMs, t1 = timeAt(y1) + core::kHourMs;
    (void)now;
    const core::LocalDate base = core::localDate(t0);
    for (int h = 0; h < 24 * 60; ++h) {
        const TimeMs t = core::localTime(base.year, base.month, base.day, h);
        if (t > t1) break;
        if (t < t0) continue;
        const float ty = yOf(t);
        const Zone z = zoneOf(t);
        const ui::Color ink = z == Zone::Past ? past : z == Zone::Present ? th::kPresentDeep : future;
        const int hour = static_cast<int>(((t - core::startOfLocalDay(t)) / core::kHourMs) % 24);
        if (hour == dayHour()) continue;  // the day's start has its dot
        if (hour % step != 0) continue;
        if (std::fabs(ty - ny) < 14.f) continue;  // the time of now is shown there
        r.drawLine({x + 4.f, ty}, {x + 10.f, ty}, 1.5f, ink.withAlpha(z == Zone::Present ? 200 : ink.a));
        r.drawTextScaled(std::to_string(hour), {x + 14.f, ty - capH * 0.62f / 2}, TextStyle::Caption,
                         z == Zone::Present ? th::kPresentDeep : th::kTextMuted.withAlpha(z == Zone::Past ? 140 : 190),
                         0.62f);
    }
    // Now: a ring on the axis, a faint line over the lane and the time in a pill
    // right of the axis (where the hour numbers are).
    if (ny >= y0 && ny <= y1) {
        r.drawLine({content_.x + 8.f, ny}, {x, ny}, 1.5f, th::kPresent.withAlpha(110));
        const std::string label = hhmm(now);
        const float w = r.measureText(label, TextStyle::Caption).x;
        const Rect pill{x + 6.f, ny - capH / 2 - 2.f, w + 14.f, capH + 4.f};
        r.fillRoundedRect(pill, pill.h / 2, th::kPresent);
        r.drawText(label, {pill.x + 7.f, pill.y + 2.f}, TextStyle::Caption, th::kSurface);
        widgets::circle(r, {x, ny}, 8.f, th::kPresent);
        widgets::circle(r, {x, ny}, 3.5f, th::kSurface);
    }
}

void TimelineScreen::drawDay(ui::Renderer& r, TimeMs day) {
    const core::Document& doc = app_.doc();
    const TimeMs now = doc.now();
    const TimeMs end = dayEnd(day);
    const float yd = yOf(day);
    const float x = ax_ - camX_;
    const float laneLeft = x - kLaneW, laneRight = x - 10.f;
    const Zone dayZone = end <= now ? Zone::Past : (day <= now ? Zone::Present : Zone::Future);
    const float capH = r.lineHeight(TextStyle::Caption);

    // Today's hours end where its axis breaks (the rest of its canvas has no time).
    const auto yEnd = [&](TimeMs t) { return t >= todayEnd_ && day == todayStart_ ? pinkEndY() : yOf(t); };
    // Tapping the lane adds an event (under the events' own hits).
    addHit({Hit::Kind::Lane, {content_.x, yd, x + 12.f - content_.x, yEnd(end) - yd}, {}});

    // Where the day begins: a line across (its dot and name: drawDayLabel).
    r.fillRect({content_.x, yd, content_.w / zoom_, 1.f}, th::kDivider);

    const std::vector<Span> spans = spansOf(day);
    const auto zoneOfSpan = [&](const Span& s) {
        if (std::max(s.end, s.start) <= now) return Zone::Past;
        return zoneOf(s.start) == Zone::Future ? Zone::Future : Zone::Present;
    };
    const auto hitFor = [&](const Span& s, const Rect& area) {
        if (s.device >= 0) addHit({Hit::Kind::DeviceEvent, area, {}, s.device});
        else addHit({Hit::Kind::Open, area, s.id});
    };
    // All-day items: soft bars under the day's name.
    float y = yd + kDayLabelH;
    for (const Span& s : spans) {
        if (!s.allDay) continue;
        ui::AlphaRenderer t(r, opacity(dayZone));
        const Rect bar{laneLeft, y, laneRight - laneLeft, kAllDayH - 6.f};
        t.fillRoundedRect(bar, bar.h / 2, s.color.withAlpha(45));
        t.fillRoundedRect({bar.x + 4.f, bar.y + 4.f, 4.f, bar.h - 8.f}, 2.f, s.color);
        t.drawText(ui::ellipsize(r, s.title, TextStyle::Caption, bar.w - 22.f), {bar.x + 14.f, bar.center().y - capH / 2},
                   TextStyle::Caption, th::kText);
        hitFor(s, bar);
        y += kAllDayH;
    }

    // Timed events: columns of overlapping ones stepping left from the axis, flags where they do not fit.
    lane::drawTimed(
        r, spans, day, end, [&](TimeMs t) { return yOf(t); }, yEnd, laneLeft, laneRight,
        [&](const Span& sp) { return opacity(zoneOfSpan(sp)); }, hitFor);
}

void TimelineScreen::drawDayLabel(ui::Renderer& r, TimeMs day) {
    const TimeMs now = app_.doc().now();
    const TimeMs end = dayEnd(day);
    const float yd = yOf(day);
    const float x = ax_ - camX_;
    const Zone zone = end <= now ? Zone::Past : (day <= now ? Zone::Present : Zone::Future);
    ui::AlphaRenderer t(r, opacity(zone));
    widgets::circle(t, {x, yd}, 5.f, zone == Zone::Present ? th::kPresent : th::kTextMuted);
    const std::string label = shortDay(day);  // pink today, grey in the past, blue later
    const ui::Color ink = zone == Zone::Present ? th::kPresentDeep : zone == Zone::Past ? th::kTextMuted : th::kAccent;
    // On a patch of its band, so the axis does not run through it.
    const ui::Color band = zone == Zone::Past ? th::kPastBand : zone == Zone::Present ? th::kPresentBand : th::kFutureBand;
    const Vec2 sz = r.measureText(label, TextStyle::BodyBold);
    const Rect patch{content_.x + 6.f - camX_, yd + 5.f, sz.x + 12.f, sz.y + 6.f};
    r.fillRoundedRect(patch, patch.h / 2, band.withAlpha(235));
    t.drawText(label, {patch.x + 6.f, patch.y + 3.f}, TextStyle::BodyBold, ink);
}

void TimelineScreen::layoutCards(ui::Renderer& r) {
    const core::Document& doc = app_.doc();
    const TimeMs now = nowMs_;
    cards_.clear();
    const Object* timeline = doc.timeline();
    const int fade = timeline ? widgets::fadeHours(*timeline) : 24;
    const TimeMs cutoff = fade >= 24 ? INT64_MIN : now - fade * core::kHourMs;
    // A day around the view, so the stacking does not change while scrolling.
    const TimeMs from = timeAt(content_.y) - 12 * core::kHourMs;
    const TimeMs to = timeAt(content_.y + viewH()) + 2 * core::kHourMs;
    const float top0 = canvasTopY(), canvasH = canvasBottomY() - top0;
    std::vector<bool> pinned;  // keeps its own place on today's canvas (the others step aside)
    for (const core::TimelinePlace& p : core::timelinePlaces(doc, now)) {
        if (p.mode == Mode::Following) continue;  // on today's canvas, a layer of its own
        if (p.at < cutoff) continue;
        if (p.at < from || p.at > to) continue;
        const Object& o = *p.object;
        Card c{p, {}, p.mode == Mode::Following ? Zone::Present : zoneOf(p.at)};
        const Vec2 size = canvas_->measureWidget(r, o);
        // Dated tasks hang on the axis smaller.
        const float scale = o.kind == ObjectKind::Task && o.schedule &&
                                    (p.mode == Mode::OnAxis || p.mode == Mode::Stopped) ? kDatedScale : 1.f;
        c.scale = scale;
        const Object* parent = doc.find(o.parent);
        // Without a deadline on the timeline: it stands on today's canvas where it was put.
        const bool free = parent && parent->kind == ObjectKind::Timeline && !o.schedule && o.position;
        const float xo = p.mode == Mode::OnAxis || p.mode == Mode::Stopped || !o.position ? 0.f : std::max(0.f, o.position->x);
        float top = 0.f;
        bool pin = false;
        switch (p.mode) {
            case Mode::OnAxis:
            case Mode::Stopped:  // ticked off: it stays at that moment on the axis (off today's canvas)
                top = yOf(p.at) - std::min(size.y, 64.f) * scale / 2;
                break;
            case Mode::Following:
                if (free) {  // inside today's canvas's edges
                    top = top0 + std::clamp(o.position->y, 0.f, std::max(0.f, canvasH - size.y));
                    pin = true;
                } else {
                    top = top0 + 14.f;  // overdue and the like: at the top, by now
                }
                break;
            case Mode::Waiting: top = yOf(p.at); break;
        }
        c.rect = {x0_ + std::min(xo, std::max(0.f, kNowCanvasW - size.x)) - camX_, top, size.x * scale, size.y * scale};
        cards_.push_back(c);
        pinned.push_back(pin);
    }
    // The active timetables' tasks, each occurrence at its hour on the axis.
    for (const core::Occurrence& oc : core::timetableOccurrences(doc, from, to)) {
        if (oc.item->kind != ObjectKind::Task || oc.start < cutoff) continue;
        Card c{core::TimelinePlace{oc.item, Mode::OnAxis, oc.start, false}, {}, zoneOf(oc.start), true, oc.end, oc.done, kDatedScale};
        const Vec2 size = canvas_->measureWidget(r, *oc.item) * kDatedScale;
        c.rect = {x0_ - camX_, yOf(oc.start) - std::min(size.y, 48.f) / 2, size.x, size.y};
        cards_.push_back(c);
        pinned.push_back(false);
    }
    // Stacked: what has its own place stays; the rest never covers anything, it moves down instead.
    std::vector<std::size_t> order(cards_.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        if (pinned[a] != pinned[b]) return static_cast<bool>(pinned[a]);
        return cards_[a].rect.y < cards_[b].rect.y;
    });
    std::vector<Rect> placed;
    float right = 0.f;
    for (std::size_t i : order) {
        Card& c = cards_[i];
        for (bool moved = !pinned[i]; moved;) {
            moved = false;
            for (const Rect& q : placed) {
                if (c.rect.x < q.right() && q.x < c.rect.right() && c.rect.y < q.bottom() + kCardGap &&
                    q.y < c.rect.bottom() + kCardGap) {
                    c.rect.y = q.bottom() + kCardGap;
                    moved = true;
                }
            }
        }
        placed.push_back(c.rect);
        right = std::max(right, c.rect.right() + camX_);
    }
    maxCamX_ = std::max(0.f, right + 16.f - (content_.x + content_.w / zoom_));
}

void TimelineScreen::drawCard(ui::Renderer& base, const Card& c, bool lifted) {
    const core::Document& doc = app_.doc();
    const Object& o = *c.place.object;
    const TimeMs now = doc.now();
    const Mode mode = c.place.mode;
    const bool dragged = !lifted && drag_ && drag_->moved && drag_->id == o.id;
    ui::AlphaRenderer r(base, dragged ? 0.3f : (lifted ? 1.f : opacity(c.zone)));
    const Rect rc = c.rect;
    const float x = ax_ - camX_;
    const bool late = c.place.overdue && !o.done;
    const float joinY = rc.y + std::min(rc.h, 64.f * c.scale) / 2;

    if (!lifted) {
        // At its hour (or where it was ticked off) it is joined to the axis there;
        // everything else looks exactly as on a task's canvas (no line to now, no stripe).
        if (mode == Mode::OnAxis || mode == Mode::Stopped) {
            const float ty = yOf(c.place.at);
            r.drawLine({x, ty}, {rc.x, joinY}, 1.5f, th::kTextMuted);
            widgets::circle(r, {x, ty}, 3.5f, th::kTextMuted);
        }
    }
    if (c.occurrence) {  // a timetable's task: this occurrence, with its own time and tick
        Object copy = o;
        copy.done = c.occDone;
        copy.schedule = core::Schedule{c.place.at, c.occEnd, false};
        canvas_->cardNotes[o.id] = {hhmm(c.place.at) + " · " + (o.parent.empty() ? std::string() : [&] {
                                        const Object* tt = doc.find(o.parent);
                                        return tt ? widgets::titleOf(*tt) : std::string();
                                    }()),
                                    th::kindColor(ObjectKind::Timetable)};
        ui::TransformRenderer small(r, {rc.x * (1.f - c.scale), rc.y * (1.f - c.scale)}, c.scale);
        canvas_->drawEmbedded(small, copy, {rc.x, rc.y, rc.w / c.scale, rc.h / c.scale}, false, lifted);
        if (!lifted) {
            addHit({Hit::Kind::Open, rc, o.id});
            addHit({Hit::Kind::OccurrenceDone, {rc.x, rc.y, 52.f * c.scale, rc.h}, o.id, -1, c.place.at});
        }
        return;
    }
    if (c.scale != 1.f) {  // a dated task, smaller: drawn as on a canvas through the scale, its own taps
        if (late && o.schedule) canvas_->cardNotes[o.id] = {"zaległe · " + widgets::whenLabel(*o.schedule, now), th::kDanger};
        ui::TransformRenderer small(r, {rc.x * (1.f - c.scale), rc.y * (1.f - c.scale)}, c.scale);
        canvas_->drawEmbedded(small, o, {rc.x, rc.y, rc.w / c.scale, rc.h / c.scale}, false, lifted);
        if (!lifted && !dragged) {
            addHit({Hit::Kind::Open, rc, o.id});
            addHit({Hit::Kind::Done, {rc.x, rc.y, 52.f * c.scale, rc.h}, o.id});
        }
        return;
    }
    // As on a canvas (CanvasScreen); an overdue task says so on its card.
    if (late && o.schedule) canvas_->cardNotes[o.id] = {"zaległe · " + widgets::whenLabel(*o.schedule, now), th::kDanger};
    canvas_->drawEmbedded(r, o, rc, !lifted && !dragged, lifted);
    // Everything ticked off but a task (whose card has one) gets a checkbox in its
    // corner; a list is done when all its tasks are.
    if (o.kind != ObjectKind::Task && core::supportsDone(o.kind)) {
        const Rect box{rc.x - 11.f, rc.y - 11.f, 22.f, 22.f};
        widgets::circle(r, box.center(), 13.f, th::kBackground);
        widgets::checkbox(r, box, o.done, th::kindColor(o.kind));
        if (!lifted) addHit({Hit::Kind::Done, box.inset(-8.f), o.id});
    }
}

void TimelineScreen::drawTopBar(ui::Renderer& r, bool canvasIn) {
    const float barBottom = viewport_.y + safe_.top + th::kTopBarHeight;
    if (drag_ && drag_->moved) {  // the trash while an element is carried
        dragBar_ = widgets::dragBar(r, {viewport_.x, viewport_.y, viewport_.w, barBottom - viewport_.y}, safe_,
                                    drag_->zone, false, {});
        return;
    }
    dragBar_ = {};
    const float topY = viewport_.y + safe_.top + 8.f;
    const Rect infoBtn{viewport_.right() - safe_.right - 12.f - 40.f, topY - 4.f, 40.f, 40.f};
    if (canvasIn) {  // today's canvas covers the left: the details button only
        widgets::circle(r, {infoBtn.center().x, infoBtn.center().y + 2.f}, 20.f, th::kShadow);
        widgets::circle(r, infoBtn.center(), 20.f, th::kSurface);
        widgets::infoButton(r, infoBtn);
        addHit({Hit::Kind::Info, infoBtn.inset(-4.f), id_});
        return;
    }
    // No bar: the day at the top of the view, short and coloured, with its all-day events.
    const TimeMs now = nowMs_;
    const TimeMs day = core::timelineDayStart(timeAt(content_.y + 1.f), dayHour());
    const Zone zone = dayEnd(day) <= now ? Zone::Past : (day <= now ? Zone::Present : Zone::Future);
    const ui::Color ink = zone == Zone::Present ? th::kPresentDeep : zone == Zone::Past ? th::kTextMuted : th::kAccent;
    const float top = viewport_.y + safe_.top + 8.f;
    const float x = viewport_.x + safe_.left + 10.f;
    const std::string label = shortDay(day);
    const Vec2 sz = r.measureText(label, TextStyle::BodyBold);
    const Rect pill{x, top, sz.x + 24.f, 32.f};
    r.fillRoundedRect(pill.translated(0, 2), 16.f, th::kShadow);
    r.fillRoundedRect(pill, 16.f, th::kSurface);
    r.drawText(label, {pill.x + 12.f, pill.center().y - sz.y / 2}, TextStyle::BodyBold, ink);
    addHit({Hit::Kind::Month, pill.inset(-6.f), {}});
    // The details: a floating round button.
    const Rect info{viewport_.right() - safe_.right - 12.f - 40.f, top - 4.f, 40.f, 40.f};
    widgets::circle(r, {info.center().x, info.center().y + 2.f}, 20.f, th::kShadow);
    widgets::circle(r, info.center(), 20.f, th::kSurface);
    widgets::infoButton(r, info);
    addHit({Hit::Kind::Info, info.inset(-4.f), id_});
    // All-day events of that day under the date, one below another (three, then how many more).
    const float capH = r.lineHeight(TextStyle::Caption);
    float cy = pill.bottom() + 6.f;
    int shown = 0, more = 0;
    for (const Span& s : spansOf(day)) {
        if (!s.allDay) continue;
        if (shown == 3) {
            ++more;
            continue;
        }
        const float maxW = std::min(162.f, safe_.clearRight(cy, cy + 26.f, x + 162.f) - x);
        const std::string title = ui::ellipsize(r, s.title, TextStyle::Caption, maxW - 22.f);
        const float w = r.measureText(title, TextStyle::Caption).x + 22.f;
        const Rect chip{x, cy, w, 26.f};
        r.fillRoundedRect(chip.translated(0, 1), 13.f, th::kShadow);
        r.fillRoundedRect(chip, 13.f, th::kSurface);
        r.fillRoundedRect({chip.x + 6.f, chip.y + 6.f, 4.f, chip.h - 12.f}, 2.f, s.color);
        r.drawText(title, {chip.x + 14.f, chip.center().y - capH / 2}, TextStyle::Caption, th::kText);
        Hit h{s.device >= 0 ? Hit::Kind::DeviceEvent : Hit::Kind::Open, chip, s.id, s.device};
        h.screen = true;
        addHit(h);
        cy += chip.h + 5.f;
        ++shown;
    }
    if (more > 0) {
        const std::string label = "+" + std::to_string(more);
        const float w = r.measureText(label, TextStyle::Caption).x + 16.f;
        const Rect chip{x, cy, w, 22.f};
        r.fillRoundedRect(chip, 11.f, th::kSurface);
        r.drawText(label, {chip.x + 8.f, chip.center().y - capH / 2}, TextStyle::Caption, th::kTextMuted);
        addHit({Hit::Kind::Month, chip.inset(-4.f), {}});
    }
}

void TimelineScreen::render(ui::Renderer& base, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    safe_ = safe;
    hits_.clear();
    device_.clear();
    base.clear(th::kBackground);
    const float top = viewport.y + safe.top;  // no bar: the timeline reaches the top
    content_ = {viewport.x + safe.left, top, viewport.w - safe.left - safe.right, viewport.bottom() - top};
    ax_ = content_.x + 10.f + kLaneW;
    x0_ = ax_ + kAxisGap;
    refreshToday();
    const TimeMs now = nowMs_;
    if (!ready_) {
        ready_ = true;
        // Elements as wide as on a canvas: zoomed out until they fit the width.
        const float needed = x0_ + th::kWidgetWidth + 16.f - content_.x;
        zoom_ = std::clamp(content_.w / needed, 0.6f, 1.f);
        inNow_ = true;
        top_ = uOf(now) - 1.5 * kHourH;
        lastNowU_ = uOf(now);
    }
    // Today's canvas (and what follows it) moves down with now: a view of it moves along.
    if (const double nowU = uOf(now); nowU != lastNowU_) {
        if ((inNow_ || shownDay() >= todayStart_) && !panning_) {
            top_ += nowU - lastNowU_;
            target_ += nowU - lastNowU_;
        }
        lastNowU_ = nowU;
    }
    if (!panning_ && !animating_ && inNow_) top_ = std::clamp(top_, nowLo(), nowHi());
    // Today's canvas over the view: the canvas itself, the axis folded on the left.
    if (slid_ && slide_ >= 1.f) {
        nowCanvas_->render(base, viewport, safe);
        drawFoldedAxis(base);
        base.fillRect({foldedRight(), viewport.y, 2.f, viewport.h}, th::kShadow.withAlpha(22));  // its edge, lying on top
        slideDrawn_ = true;
        return;
    }

    // Everything on the timeline is drawn in view coordinates through the zoom.
    base.pushClip(content_);
    const Vec2 origin{content_.x, content_.y};
    ui::TransformRenderer r(base, origin * (1.f - zoom_), zoom_);
    drawBands(r);
    addHit({Hit::Kind::Free, {content_.x, content_.y, content_.w / zoom_, viewH()}, {}});
    const TimeMs viewTop = timeAt(content_.y), viewBottom = timeAt(content_.y + viewH());
    for (TimeMs d = core::timelineDayStart(viewTop, dayHour()); d < viewBottom; d = dayEnd(d)) drawDay(r, d);
    drawAxis(r);
    for (TimeMs d = core::timelineDayStart(viewTop, dayHour()); d < viewBottom; d = dayEnd(d)) drawDayLabel(r, d);
    layoutCards(r);
    canvas_->beginEmbedded(content_, origin, zoom_);
    canvas_->cardNotes.clear();
    for (const Card& c : cards_) drawCard(r, c, false);
    if (drag_ && drag_->moved && drag_->zone == widgets::DropZone::None) {
        for (const Card& c : cards_) {
            if (c.place.object->id != drag_->id) continue;
            Card lifted = c;
            const Vec2 p = toView(drag_->finger) - drag_->grab;
            lifted.rect = {p.x, p.y, drag_->size.x, drag_->size.y};
            ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);
            drawCard(faded, lifted, true);
        }
    }
    // Pulled past the left edge: what letting go opens.
    if (camX_ < 0.f && slide_ == 0.f) {
        const float gap = -camX_ * zoom_;
        const bool ready = !pullBlocked_ && -rawX_ * zoom_ > kDeadlinesPull;
        const std::string label = "Terminy";
        const ui::Vec2 sz = base.measureText(label, TextStyle::BodyBold);
        const Rect pill{content_.x + std::max(8.f, gap / 2 - sz.x / 2 - 14.f), content_.center().y - 20.f, sz.x + 28.f, 40.f};
        base.fillRoundedRect(pill, 20.f, ready ? th::kPresent : th::kSurface);
        base.drawText(label, {pill.x + 14.f, pill.center().y - sz.y / 2}, TextStyle::BodyBold,
                      ready ? th::kSurface : th::kText);
    }
    base.popClip();

    // Today's canvas lying on the view (at rest, or being dragged over it).
    drawSheet(base);

    // Away from the next 24 hours: a round button back to the present.
    const bool below = viewBottom < now, above = viewTop > now + core::kDayMs;
    if ((below || above) && !drag_ && slide_ == 0.f) {
        const float cy = below ? viewport.bottom() - safe.bottom - th::kPad - kNowButtonR
                               : content_.y + th::kPad + kNowButtonR;
        const Vec2 c{content_.center().x, cy};
        widgets::circle(base, {c.x, c.y + 3.f}, kNowButtonR, th::kShadow.withAlpha(50));
        widgets::circle(base, c, kNowButtonR, th::kPresent);
        const float d = below ? 1.f : -1.f;  // pointing to where the present is
        base.drawLine({c.x, c.y - 9.f * d}, {c.x, c.y + 9.f * d}, 2.5f, th::kSurface);
        base.drawLine({c.x, c.y + 9.f * d}, {c.x - 7.f, c.y + 2.f * d}, 2.5f, th::kSurface);
        base.drawLine({c.x, c.y + 9.f * d}, {c.x + 7.f, c.y + 2.f * d}, 2.5f, th::kSurface);
        addHit({Hit::Kind::Now,
                {c.x - kNowButtonR - 6.f, c.y - kNowButtonR - 6.f, 2 * kNowButtonR + 12.f, 2 * kNowButtonR + 12.f},
                {}});
    }
    drawTopBar(base, false);
    if (!drag_ && slide_ == 0.f) addHit({Hit::Kind::Fab, widgets::fab(base, viewport, safe), id_});
}

// ---- input -------------------------------------------------------------------------------

void TimelineScreen::createAt(Vec2 screen) {
    const Vec2 p = toView(screen);
    const TimeMs now = nowMs_;
    float xo = std::max(0.f, p.x + camX_ - x0_ - 24.f);
    if (xo < 24.f) xo = 0.f;  // the first column
    TimeMs anchor = now;
    float yo = 0.f;
    std::string when = "od teraz";
    if (inCanvas(p.y)) {  // today: onto its canvas (lying beside), moving with the present
        yo = std::max(0.f, p.y - canvasTopY() - 20.f);
    } else if (p.y > canvasBottomY()) {  // a later day: it waits there until that day
        anchor = roundQuarter(timeAt(p.y));
        when = widgets::whenLabel(core::Schedule{anchor, anchor, false}, now);
        if (when.rfind("jutro", 0) == 0) when.replace(0, 5, "jutra");
        when = "od " + when;
    } else {
        app_.showMessage("W przeszłości nie można nic dodać");
        return;
    }
    App& app = app_;
    std::vector<Action> actions;
    for (ObjectKind k : {ObjectKind::Task, ObjectKind::Note, ObjectKind::TaskList, ObjectKind::Calendar,
                         ObjectKind::MindMap, ObjectKind::Agenda})
        actions.push_back({std::string(core::kindDisplayName(k)),
                           [&app, k, anchor, xo, yo] { app.createOnTimeline(k, anchor, xo, yo); }});
    app.showActions("Nowe na osi czasu, " + when, std::move(actions));
}

void TimelineScreen::finishDrag() {
    const Drag d = *drag_;
    drag_.reset();
    if (!d.moved) return;
    core::Document& doc = app_.doc();
    const Object* o = doc.find(d.id);
    if (!o) return;
    if (d.zone == widgets::DropZone::Trash) {
        app_.removeObject(d.id);
        return;
    }
    const Object* parent = doc.find(o->parent);
    if (!parent || parent->kind != ObjectKind::Timeline) return;  // a dated task from elsewhere stays at its deadline
    refreshToday();
    const Vec2 tl = toView(d.finger) - d.grab;
    float xo = std::max(0.f, tl.x + camX_ - x0_);  // never left of the axis
    if (xo < 24.f) xo = 0.f;
    if (o->schedule || o->done) {  // sideways only
        (void)doc.setPosition(d.id, {std::round(xo), o->position ? o->position->y : 0.f});
        return;
    }
    // Without a deadline: anywhere on today's canvas, or on a later day (never into the past).
    const TimeMs now = nowMs_;
    const float top0 = canvasTopY(), bottom = canvasBottomY();
    if (tl.y > bottom) {
        const TimeMs anchor = roundQuarter(timeAt(tl.y));
        (void)doc.setPosition(d.id, {std::round(xo), 0.f});
        (void)doc.setAnchor(d.id, anchor);
        app_.showMessage("Od " + widgets::whenLabel(core::Schedule{anchor, anchor, false}, now));
        return;
    }
    const float yo = std::clamp(tl.y - top0, 0.f, std::max(0.f, bottom - top0 - d.size.y));
    (void)doc.setPosition(d.id, {std::round(xo), std::round(yo)});
    if (o->anchorMs > now) (void)doc.setAnchor(d.id, now);  // back to today
}

void TimelineScreen::panBy(float dy, float dx, Vec2 at) {
    // Past the left edge the finger must keep pulling that way (within 45
    // degrees of it); once it strays, letting go cannot open "Terminy".
    if (rawX_ < 0.f && std::hypot(dx, dy) > 2.f && !(dx > 0.f && std::fabs(dy) <= dx)) pullBlocked_ = true;
    // Today's canvas follows a drag that starts on it while the finger goes left (within
    // 45 degrees); once it strays, the canvas goes back and the drag moves the view.
    if (!panning_ && !slid_) {
        const auto hit = hitAt(at);
        opening_ = hit && hit->kind == Hit::Kind::Sheet;
        openBlocked_ = false;
        carryDx_ = 0.f;
    }
    if (opening_ && !openBlocked_ && std::hypot(dx, dy) > 2.f && !(dx < 0.f && std::fabs(dy) <= -dx)) {
        openBlocked_ = true;
        opening_ = false;  // it slides back to rest
    }
    const float carry = opening_ ? dx : 0.f;
    if (opening_) dx = dy = 0.f;  // the view stays while the canvas is carried
    // Finger movement on the screen, in view dp.
    dy /= zoom_;
    dx /= zoom_;
    const double lo = nowLo(), hi = nowHi();
    const float span = static_cast<float>(hi - lo);
    if (!panning_) {  // where the finger takes over, as an unclamped distance
        panning_ = true;
        animating_ = false;
        velocity_ = 0.f;
        float d = static_cast<float>(top_ - lo);
        if (inNow_) {
            if (d < 0.f) d /= kRubber;
            else if (d > span) d = span + (d - span) / kRubber;
        }
        raw_ = d;
        rawX_ = camX_ < 0.f ? camX_ / kRubber : camX_;
    }
    // Both ways at once, like a canvas; sideways past the left edge a rubber band towards
    // "Terminy", past the right edge today's canvas coming in from the left.
    if (opening_) {  // carried towards the axis: it comes over the view
        carryDx_ += carry;
        slide_ = std::clamp(-carryDx_ / std::max(40.f, sheetRestX() - foldedRight()), 0.f, 1.f);
    }
    if (!slid_) {  // with today's canvas over the view, the view does not scroll sideways
        rawX_ -= dx;
        camX_ = rawX_ < 0.f ? rawX_ * kRubber : std::min(rawX_, maxCamX_);
    }
    raw_ -= dy;
    float d = raw_;
    if (inNow_) {  // leaving the present: the view follows only part of the way
        if (d < 0.f) d *= kRubber;
        else if (d > span) d = span + (d - span) * kRubber;
    }
    top_ = lo + static_cast<double>(d);
}

void TimelineScreen::releasePan(float velocityY) {
    if (!panning_) return;
    panning_ = false;
    if (opening_) {  // let go while pulling today's canvas in: in when a third of the way, otherwise back
        opening_ = false;
        if (!openBlocked_ && slide_ > 0.3f) unfold();
        openBlocked_ = false;
        pullBlocked_ = false;
        rawX_ = 0.f;
        if (inNow_) animateTo(top_);
        return;
    }
    openBlocked_ = false;
    const bool toDeadlines = !slid_ && !pullBlocked_ && -rawX_ * zoom_ > kDeadlinesPull;
    pullBlocked_ = false;
    rawX_ = 0.f;
    if (!slid_) camX_ = std::clamp(camX_, 0.f, maxCamX_);
    if (toDeadlines) {
        animateTo(top_);
        app_.openDeadlines();
        return;
    }
    velocityY /= zoom_;
    const double lo = nowLo(), hi = nowHi();
    if (!inNow_) {
        // Free; back onto the present, it holds there again.
        if (top_ >= lo && top_ <= hi) inNow_ = true;
        velocity_ = -velocityY;
        return;
    }
    const float span = static_cast<float>(hi - lo);
    const float excess = raw_ < 0.f ? raw_ : (raw_ > span ? raw_ - span : 0.f);
    if (excess != 0.f) {
        // Out of the present only for a firm pull (far enough on the screen, or a fast flick past the edge).
        const int dir = excess > 0.f ? 1 : -1;
        const float onScreen = std::fabs(excess) * zoom_;
        const bool flick = std::fabs(velocityY * zoom_) > 1800.f && onScreen > 40.f && (velocityY < 0.f) == (dir > 0);
        if (onScreen > kPageDist || flick) leaveNow(dir);
        else animateTo(dir > 0 ? hi : lo);
        return;
    }
    velocity_ = -velocityY;  // a flick keeps going, but stops at the present's edge
}

void TimelineScreen::onGesture(const Gesture& g) {
    core::Document& doc = app_.doc();
    refreshToday();
    if (slid_) {  // today's canvas over the view: it has the gestures; a tap on the folded axis puts it down
        if (slide_ < 1.f) return;
        if (g.type == Gesture::Type::Tap && g.pos.x < foldedRight()) {
            fold(0);
            return;
        }
        nowCanvas_->onGesture(g);
        return;
    }
    switch (g.type) {
        case Gesture::Type::Tap: {
            const auto hit = hitAt(g.pos);
            // The chrome and the checkboxes first, then what the elements show
            // (rows, links, opening), then the lane and the free space.
            if (hit && (hit->kind == Hit::Kind::Info || hit->kind == Hit::Kind::Fab || hit->kind == Hit::Kind::Now ||
                        hit->kind == Hit::Kind::Month || hit->kind == Hit::Kind::Sheet ||
                        hit->kind == Hit::Kind::Done || hit->kind == Hit::Kind::OccurrenceDone ||
                        hit->kind == Hit::Kind::Open)) {
                switch (hit->kind) {
                    case Hit::Kind::Open: app_.navigateTo(hit->id); break;  // a timetable's task
                    case Hit::Kind::OccurrenceDone:
                        if (const Object* o = doc.find(hit->id)) {
                            const bool done = std::find(o->doneOccurrences.begin(), o->doneOccurrences.end(), hit->when) !=
                                              o->doneOccurrences.end();
                            (void)doc.setOccurrenceDone(hit->id, hit->when, !done);
                        }
                        break;
                    case Hit::Kind::Info: app_.openDetails(id_); break;
                    case Hit::Kind::Now: showNow(); break;
                    case Hit::Kind::Sheet: unfold(); break;
                    case Hit::Kind::Month: {  // a month: jump straight to a day
                        const int hour = dayHour();
                        app_.pushOverlay(std::make_unique<MonthSheet>(
                            app_, "Przejdź do dnia", shownDay(), [this, hour](TimeMs day) {
                                const core::LocalDate d = core::localDate(day);
                                jumpTo(core::localTime(d.year, d.month, d.day, hour));
                                return true;
                            }));
                        break;
                    }
                    case Hit::Kind::Done:
                        app_.toggleDone(hit->id);
                        break;
                    default: {  // Fab: at the first free spot from the top of today's canvas, in the first column
                        const float top0 = canvasTopY();
                        std::vector<Rect> taken;
                        for (const Card& c : cards_)
                            if (c.rect.x < x0_ - camX_ + th::kWidgetWidth && c.rect.right() > x0_ - camX_) taken.push_back(c.rect);
                        std::sort(taken.begin(), taken.end(), [](const Rect& a, const Rect& b) { return a.y < b.y; });
                        float yo = 0.f;
                        for (const Rect& q : taken)
                            if (q.y - top0 < yo + 80.f && q.bottom() - top0 + kCardGap > yo) yo = q.bottom() - top0 + kCardGap;
                        unfold();  // it goes onto today's canvas: shown
                        newFromNow(yo);
                        break;
                    }
                }
                return;
            }
            if (canvas_->tapEmbedded(g.pos)) return;
            if (!hit) return;
            switch (hit->kind) {
                case Hit::Kind::Open: app_.navigateTo(hit->id); break;
                case Hit::Kind::Lane: app_.createTimelineEvent(roundQuarter(timeAt(toView(g.pos).y))); break;
                case Hit::Kind::Free: createAt(g.pos); break;
                case Hit::Kind::DeviceEvent:
                    if (hit->index >= 0 && hit->index < static_cast<int>(device_.size())) {
                        const ui::DeviceEvent& e = device_[static_cast<std::size_t>(hit->index)];
                        std::string text = e.title;
                        if (!e.allDay) text += ", " + hhmm(e.startMs) + "–" + hhmm(e.endMs);
                        if (!e.calendar.empty()) text += " · " + e.calendar;
                        app_.showMessage(text);
                    }
                    break;
                default: break;
            }
            break;
        }
        case Gesture::Type::LongPress: {
            // Any element can be carried: sideways, to a later day, or to the trash.
            const Vec2 v = toView(g.pos);
            for (auto it = cards_.rbegin(); it != cards_.rend(); ++it) {
                if (it->occurrence || !it->rect.inset(-12.f).contains(v)) continue;  // occurrences stay where they are
                animating_ = false;
                velocity_ = 0.f;
                drag_ = Drag{it->place.object->id, v - Vec2{it->rect.x, it->rect.y}, g.pos, {it->rect.w, it->rect.h}};
                return;
            }
            break;
        }
        case Gesture::Type::Drag:
            if (drag_) {
                drag_->finger = g.pos;
                drag_->moved = true;
                drag_->zone = dragBar_.at(g.pos);
            }
            break;
        case Gesture::Type::DragEnd:
            if (drag_) finishDrag();
            break;
        case Gesture::Type::Pan:
            if (!drag_ && !pinching_) panBy(g.delta.y, g.delta.x, g.pos - g.delta);
            break;
        case Gesture::Type::PanEnd: releasePan(g.velocity.y); break;
        case Gesture::Type::Pinch:
            if (drag_) break;
            if (!pinching_) {  // a pan turned into a pinch: no page turn from it
                pinching_ = true;
                panning_ = false;
                velocity_ = 0.f;
            }
            zoomAt(g.pos, g.scale);
            top_ -= static_cast<double>(g.delta.y / zoom_);
            camX_ = std::clamp(camX_ - g.delta.x / zoom_, 0.f, std::max(maxCamX_, camX_));
            break;
        case Gesture::Type::PinchEnd:
            pinching_ = false;
            if (inNow_) top_ = std::clamp(top_, nowLo(), nowHi());
            break;
        case Gesture::Type::Cancel:
            drag_.reset();
            pinching_ = false;
            pullBlocked_ = true;  // a cancelled touch opens nothing
            releasePan(0.f);
            break;
        default: break;
    }
}

void TimelineScreen::onScroll(const ui::ScrollEvent& e) {
    refreshToday();
    if (slid_) {
        nowCanvas_->onScroll(e);
        return;
    }
    if (e.zoom) {
        zoomAt(e.pos, e.dy > 0.f ? 1.1f : 1.f / 1.1f);
        return;
    }
    animating_ = false;
    velocity_ = 0.f;
    const double lo = nowLo(), hi = nowHi();
    top_ -= static_cast<double>(e.dy / zoom_);
    if (!inNow_) {
        if (top_ >= lo && top_ <= hi) inNow_ = true;  // back onto the present
        return;
    }
    // The wheel stops at the present's edge; pushing on there leaves it.
    if (top_ < lo || top_ > hi) {
        wheelOver_ += static_cast<float>(top_ < lo ? lo - top_ : top_ - hi) * zoom_;
        const int dir = top_ < lo ? -1 : 1;
        top_ = std::clamp(top_, lo, hi);
        if (wheelOver_ > kPageDist) {
            wheelOver_ = 0.f;
            leaveNow(dir);
        }
    } else {
        wheelOver_ = 0.f;
    }
}

void TimelineScreen::update(float dt) {
    if (!opening_) {  // today's canvas sliding in or away
        const float target = slid_ ? 1.f : 0.f;
        if (slide_ != target) {
            slide_ += (target - slide_) * (1.f - std::exp(-dt * 14.f));
            if (std::fabs(target - slide_) < 0.01f) slide_ = target;
        }
    }
    if (slid_ && slide_ >= 1.f) nowCanvas_->update(dt);
    if (animating_) {
        const double k = 1.0 - std::exp(-static_cast<double>(dt) * 10.0);
        top_ += (target_ - top_) * k;
        if (std::fabs(target_ - top_) < 0.5) {
            top_ = target_;
            animating_ = false;
        }
    } else if (!panning_ && std::fabs(velocity_) > 5.f) {
        top_ += static_cast<double>(velocity_ * dt);
        velocity_ *= std::pow(0.05f, dt);
        if (inNow_) {
            const double lo = nowLo(), hi = nowHi();
            if (top_ <= lo || top_ >= hi) velocity_ = 0.f;
            top_ = std::clamp(top_, lo, hi);
        }
    } else if (!panning_) {
        velocity_ = 0.f;
    }
}

bool TimelineScreen::isAnimating() const {
    if (slide_ != (slid_ ? 1.f : 0.f) || (slid_ && !slideDrawn_)) return true;
    if (slide_ > 0.f && nowCanvas_->isAnimating()) return true;
    return animating_ || std::fabs(velocity_) > 5.f || drag_.has_value();
}

bool TimelineScreen::cancelDrag() {
    if (slid_ && nowCanvas_->cancelDrag()) return true;
    if (!drag_) return false;
    drag_.reset();
    return true;
}

}  // namespace drugie::app
