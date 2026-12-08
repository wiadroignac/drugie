#include "drugie/app/TimelineScreen.hpp"

#include <algorithm>
#include <climits>
#include <cmath>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/ui/AlphaRenderer.hpp"
#include "drugie/ui/TextLayout.hpp"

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
constexpr float kCardH = 54.f;
constexpr float kCardGap = 8.f;
constexpr float kCapsuleW = 12.f;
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

std::string dayName(TimeMs dayStart) {
    const core::LocalDate d = core::localDate(dayStart);
    return std::string(th::weekdayName(core::weekdayMondayFirst(d.year, d.month, d.day))) + ", " +
           std::to_string(d.day) + " " + std::string(th::monthGenitive(d.month));
}

// The first line of a text with its links shown as their targets' titles.
std::string firstLine(const core::Document& doc, const std::string& body) {
    std::string out;
    for (const core::TextSegment& seg : core::splitLinks(body)) {
        if (!seg.link) out += seg.text;
        else if (const Object* t = doc.find(*seg.link)) out += widgets::titleOf(*t);
        else out += seg.text;
    }
    const std::size_t nl = out.find('\n');
    return nl == std::string::npos ? out : out.substr(0, nl);
}
}  // namespace

// ---- time and position ---------------------------------------------------------------------

int TimelineScreen::dayHour() const { return core::dayStartHourOf(app_.doc()); }
TimeMs TimelineScreen::dayEnd(TimeMs dayStart) const { return core::timelineNextDay(dayStart, dayHour()); }
double TimelineScreen::msPerDp() const { return static_cast<double>(core::kHourMs) / kHourH; }

float TimelineScreen::yOf(TimeMs t) const {
    return content_.y + static_cast<float>((static_cast<double>(t) - top_) / msPerDp());
}

TimeMs TimelineScreen::timeAt(float y) const {
    return static_cast<TimeMs>(top_ + static_cast<double>(y - content_.y) * msPerDp());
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

double TimelineScreen::minTop(TimeMs day) const { return static_cast<double>(day) - kTopRoom * msPerDp(); }

double TimelineScreen::maxTop(TimeMs day) const {
    const float visible = content_.h - safe_.bottom;  // above the system's bottom bar
    const double top = static_cast<double>(dayEnd(day)) + (kBottomRoom - visible) * msPerDp();
    return std::max(top, minTop(day));
}

void TimelineScreen::startAt(TimeMs day, double top) {
    day_ = day;
    target_ = std::clamp(top, minTop(day), maxTop(day));
    animating_ = true;
    velocity_ = 0.f;
}

void TimelineScreen::showNow() {
    const TimeMs now = app_.doc().now();
    startAt(core::timelineDayStart(now, dayHour()), static_cast<double>(now - 3 * core::kHourMs / 2));
}

void TimelineScreen::turnDay(int dir) {
    if (dir > 0) {
        const TimeMs next = dayEnd(day_);
        startAt(next, minTop(next));
    } else {
        const TimeMs prev = core::timelineDayStart(day_ - 1, dayHour());
        startAt(prev, maxTop(prev));
    }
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
    std::stable_sort(out.begin(), out.end(), [](const Span& a, const Span& b) {
        if (a.allDay != b.allDay) return a.allDay;
        return a.start != b.start ? a.start < b.start : a.end > b.end;
    });
    return out;
}

// ---- drawing ------------------------------------------------------------------------------

void TimelineScreen::addHit(Hit h) {
    if (h.kind != Hit::Kind::Info && h.kind != Hit::Kind::Fab && h.kind != Hit::Kind::Now) {
        h.rect = h.rect.intersection(content_);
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
    const float ny = std::clamp(yOf(now), content_.y, content_.bottom());
    const float ey = std::clamp(yOf(dayEnd(core::timelineDayStart(now, dayHour()))), content_.y, content_.bottom());
    r.fillRect({content_.x, content_.y, content_.w, ny - content_.y}, th::kPastBand);
    r.fillRect({content_.x, ny, content_.w, ey - ny}, th::kPresentBand);
    r.fillRect({content_.x, ey, content_.w, content_.bottom() - ey}, th::kFutureBand);
}

void TimelineScreen::drawAxis(ui::Renderer& r) {
    const TimeMs now = app_.doc().now();
    const float x = ax_ - camX_;
    const float y0 = content_.y, y1 = content_.bottom();
    const float ny = yOf(now);
    const float ey = yOf(dayEnd(core::timelineDayStart(now, dayHour())));
    const ui::Color past = th::kPastInk.withAlpha(150), future = th::kFutureInk.withAlpha(170);
    // Past and future: a thin soft line; the present: a wide pink one with a glow.
    if (ny > y0) r.drawLine({x, y0}, {x, std::min(ny, y1)}, 2.f, past);
    if (ey < y1) r.drawLine({x, std::max(ey, y0)}, {x, y1}, 2.f, future);
    if (ey > y0 && ny < y1) {
        const float a = std::max(ny, y0), b = std::min(ey, y1);
        r.fillRoundedRect({x - 7.f, a - 7.f, 14.f, b - a + 14.f}, 7.f, th::kPresent.withAlpha(36));
        r.fillRoundedRect({x - 2.5f, a, 5.f, b - a}, 2.5f, th::kPresent);
    }
    // A short tick and a small number every hour.
    const float capH = r.lineHeight(TextStyle::Caption);
    const TimeMs t0 = timeAt(y0) - core::kHourMs, t1 = timeAt(y1) + core::kHourMs;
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
    const float laneLeft = content_.x + 10.f - camX_, laneRight = x - 10.f;
    const Zone dayZone = end <= now ? Zone::Past : (day <= now ? Zone::Present : Zone::Future);
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);

    // Tapping the lane adds an event (under the events' own hits).
    addHit({Hit::Kind::Lane, {content_.x, yd, x + 12.f - content_.x, yOf(end) - yd}, {}});

    // Where the day begins: a line across (its dot and name: drawDayLabel).
    r.fillRect({content_.x, yd, content_.w, 1.f}, th::kDivider);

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

    // Timed events: overlapping ones stand in columns stepping left from the axis.
    struct Placed {
        const Span* s;
        int col = 0, cluster = 0;
        float ys = 0.f, ye = 0.f;
    };
    std::vector<Placed> placed;
    std::vector<TimeMs> colEnd;
    std::vector<int> clusterCols;
    TimeMs clusterEnd = INT64_MIN;
    for (const Span& s : spans) {
        if (s.allDay) continue;
        if (clusterCols.empty() || s.start >= clusterEnd) {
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
        const float ys = yOf(std::max(s.start, day));
        placed.push_back({&s, col, static_cast<int>(clusterCols.size()) - 1, ys,
                          std::max(yOf(std::min(std::max(s.end, s.start), end)), ys + 8.f)});
    }
    struct Flag {
        const Placed* p;
        Rect capsule;
        float left;
    };
    std::vector<Flag> flags;
    for (const Placed& p : placed) {
        const Span& s = *p.s;
        ui::AlphaRenderer t(r, opacity(zoneOfSpan(s)));
        const std::string when = hhmm(s.start) + " · " + widgets::durationLabel(s.end - s.start);
        const bool alone = clusterCols[static_cast<std::size_t>(p.cluster)] == 1;
        const float innerW = laneRight - laneLeft - 20.f;
        const bool inside = alone && p.ye - p.ys >= lh + capH + 10.f && r.measureText(s.title, TextStyle::Body).x <= innerW &&
                            r.measureText(when, TextStyle::Caption).x <= innerW;
        if (inside) {  // wide, labelled inside
            const Rect cap{laneLeft, p.ys, laneRight - laneLeft, p.ye - p.ys};
            t.fillRoundedRect(cap, std::min(14.f, std::min(cap.w, cap.h) / 2.f), s.color.withAlpha(56));
            t.fillRoundedRect({cap.x + 5.f, cap.y + 5.f, 4.f, cap.h - 10.f}, 2.f, s.color);
            t.drawText(when, {cap.x + 16.f, cap.y + 5.f}, TextStyle::Caption, th::kTextMuted);
            t.drawText(s.title, {cap.x + 16.f, cap.y + 5.f + capH}, TextStyle::Body, th::kText);
            hitFor(s, cap);
            continue;
        }
        const float right = laneRight - static_cast<float>(p.col) * (kCapsuleW + 4.f);
        const Rect cap{right - kCapsuleW, p.ys, kCapsuleW, p.ye - p.ys};
        t.fillRoundedRect(cap, kCapsuleW / 2, s.color.withAlpha(190));
        hitFor(s, cap.inset(-4.f, 0.f));
        const int cols = clusterCols[static_cast<std::size_t>(p.cluster)];
        flags.push_back({&p, cap, laneRight - static_cast<float>(cols) * (kCapsuleW + 4.f) + 4.f});
    }
    // Flags: a line at the start, the time above it, the name and length below
    // (pushed down while the one above is still in the way).
    float freeY = -1e9f;
    for (const Flag& f : flags) {
        const Span& s = *f.p->s;
        ui::AlphaRenderer t(r, opacity(zoneOfSpan(s)));
        const float ly = std::max(f.capsule.y, freeY + capH + 2.f);
        const float textRight = f.left - 6.f;
        const ui::Color ink = th::kTextMuted;
        if (ly > f.capsule.y + 0.5f) t.drawLine({f.capsule.x, f.capsule.y}, {f.capsule.x - 6.f, ly}, 1.2f, ink);
        t.drawLine({laneLeft, ly}, {ly > f.capsule.y + 0.5f ? f.capsule.x - 6.f : f.capsule.x, ly}, 1.2f, ink);
        const std::string time = hhmm(s.start);
        t.drawText(time, {textRight - r.measureText(time, TextStyle::Caption).x, ly - capH - 1.f}, TextStyle::Caption,
                   th::kText);
        t.drawText(ui::ellipsize(r, s.title, TextStyle::Body, std::max(20.f, textRight - laneLeft)), {laneLeft, ly + 2.f},
                   TextStyle::Body, th::kText);
        const std::string dur = widgets::durationLabel(s.end - s.start);
        t.drawText(dur, {textRight - r.measureText(dur, TextStyle::Caption).x, ly + 2.f + lh}, TextStyle::Caption,
                   th::kTextMuted);
        hitFor(s, {laneLeft, ly - capH - 1.f, textRight - laneLeft, capH + 3.f + lh + capH});
        freeY = ly + 2.f + lh + capH;
    }
}

void TimelineScreen::drawDayLabel(ui::Renderer& r, TimeMs day) {
    const TimeMs now = app_.doc().now();
    const TimeMs end = dayEnd(day);
    const float yd = yOf(day);
    const float x = ax_ - camX_;
    const Zone zone = end <= now ? Zone::Past : (day <= now ? Zone::Present : Zone::Future);
    ui::AlphaRenderer t(r, opacity(zone));
    widgets::circle(t, {x, yd}, 5.f, zone == Zone::Present ? th::kPresent : th::kTextMuted);
    const TimeMs today = core::timelineDayStart(now, dayHour());
    std::string label = dayName(day);
    if (day == today) label = "Dziś · " + label;
    else if (day == dayEnd(today)) label = "Jutro · " + label;
    else if (end == today) label = "Wczoraj · " + label;
    // On a patch of its band, so the axis does not run through it.
    const ui::Color band = zone == Zone::Past ? th::kPastBand : zone == Zone::Present ? th::kPresentBand : th::kFutureBand;
    const Vec2 sz = r.measureText(label, TextStyle::BodyBold);
    const Rect patch{content_.x + 6.f - camX_, yd + 5.f, sz.x + 12.f, sz.y + 6.f};
    r.fillRoundedRect(patch, patch.h / 2, band.withAlpha(235));
    t.drawText(label, {patch.x + 6.f, patch.y + 3.f}, TextStyle::BodyBold, day == today ? th::kPresentDeep : th::kText);
}

void TimelineScreen::layoutCards(ui::Renderer& r) {
    (void)r;
    const core::Document& doc = app_.doc();
    const TimeMs now = doc.now();
    cards_.clear();
    const Object* timeline = doc.timeline();
    const int fade = timeline ? widgets::fadeHours(*timeline) : 24;
    const TimeMs cutoff = fade >= 24 ? INT64_MIN : now - fade * core::kHourMs;
    // A day around the view, so the stacking does not change while scrolling.
    const TimeMs from = timeAt(content_.y) - 12 * core::kHourMs, to = timeAt(content_.bottom()) + 2 * core::kHourMs;
    const float nowY = yOf(now);
    for (const core::TimelinePlace& p : core::timelinePlaces(doc, now)) {
        if (p.mode != Mode::Following && p.at < cutoff) continue;
        if (p.at < from || p.at > to) continue;
        Card c{p, {}, p.mode == Mode::Following ? Zone::Present : zoneOf(p.at)};
        const float xo = p.mode == Mode::OnAxis || !p.object->position ? 0.f : std::max(0.f, p.object->position->x);
        float top = 0.f;
        switch (p.mode) {
            case Mode::OnAxis:
            case Mode::Stopped: top = yOf(p.at) - kCardH / 2; break;
            case Mode::Following: top = nowY + 12.f; break;
            case Mode::Waiting: top = yOf(p.at); break;
        }
        c.rect = {x0_ + xo - camX_, top, cardW_, kCardH};
        cards_.push_back(c);
    }
    std::stable_sort(cards_.begin(), cards_.end(), [](const Card& a, const Card& b) { return a.rect.y < b.rect.y; });
    // Stacked: a card never covers another one; it moves down instead.
    std::vector<Rect> placed;
    float right = 0.f;
    for (Card& c : cards_) {
        for (bool moved = true; moved;) {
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
    maxCamX_ = std::max(0.f, right + 12.f - content_.right());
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
    const float lh = r.lineHeight(TextStyle::BodyBold), capH = r.lineHeight(TextStyle::Caption);
    const bool late = c.place.overdue && !o.done;

    // Joined to the axis: at its hour, or (moving with the present) at now.
    if (!lifted) {
        if (mode == Mode::OnAxis) {
            const float ty = yOf(c.place.at);
            r.drawLine({x, ty}, {rc.x, rc.center().y}, 1.5f, th::kTextMuted);
            widgets::circle(r, {x, ty}, 3.5f, th::kTextMuted);
        } else if (mode == Mode::Following) {
            r.drawLine({x + 8.f, yOf(now)}, {rc.x, rc.center().y}, 1.5f,
                       (late ? th::kDanger : th::kPresent).withAlpha(90));
        }
    }
    if (lifted) r.fillRoundedRect(rc.translated(0, 8).inset(-3.f), 17.f, th::kShadow.withAlpha(70));
    else r.fillRoundedRect(rc.translated(0, 2), 14.f, th::kShadow);
    r.fillRoundedRect(rc, 14.f, th::kSurface);
    // A stripe tells how it moves: with the present (pink, red when overdue), waiting (cool).
    ui::Color stripe{0, 0, 0, 0};
    if (mode == Mode::Following) stripe = late ? th::kDanger : th::kPresent;
    else if (mode == Mode::Waiting) stripe = th::kFutureInk;
    else if (late) stripe = th::kDanger;
    if (stripe.a) r.fillRoundedRect({rc.x + 3.f, rc.y + 8.f, 4.f, rc.h - 16.f}, 2.f, stripe);

    const Rect box{rc.x + 14.f, rc.center().y - 11.f, 22.f, 22.f};
    widgets::checkbox(r, box, o.done, th::kindColor(o.kind == ObjectKind::Note ? ObjectKind::Note : ObjectKind::Task));
    const float tx = box.right() + 10.f, avail = rc.right() - 10.f - tx;
    std::string sub;
    ui::Color subColor = th::kTextMuted;
    if (late) {
        sub = "zaległe";
        if (o.schedule) sub += " · " + widgets::whenLabel(*o.schedule, now);
        subColor = th::kDanger;
    } else if (o.done && mode == Mode::Stopped) {
        sub = (c.place.overdue ? "po terminie, zrobione " : "zrobione ") + hhmm(c.place.at);
    } else if (mode == Mode::OnAxis) {
        sub = hhmm(c.place.at);
    } else if (o.schedule) {
        sub = "termin " + widgets::whenLabel(*o.schedule, now);
    } else if (mode == Mode::Waiting) {
        sub = "od " + widgets::whenLabel(core::Schedule{c.place.at, c.place.at, false}, now);
    } else if (o.kind == ObjectKind::Note) {
        sub = o.body.empty() ? std::string("Notatka") : firstLine(doc, o.body);
    } else {
        std::size_t n = 0;
        for (const Object* k : doc.children(o.id)) n += k->kind != ObjectKind::Timeline;
        sub = n ? th::elementCount(n) : std::string(o.id == core::kRootId ? "Zadanie główne" : "Zadanie");
    }
    const float ty = rc.center().y - (lh + capH) / 2;
    const std::string title = ui::ellipsize(r, widgets::titleOf(o), TextStyle::BodyBold, avail);
    r.drawText(title, {tx, ty}, TextStyle::BodyBold, o.done ? th::kTextMuted : th::kText);
    if (o.done) r.fillRect({tx, ty + lh * 0.55f, r.measureText(title, TextStyle::BodyBold).x, 1.5f}, th::kTextMuted);
    r.drawText(ui::ellipsize(r, sub, TextStyle::Caption, avail), {tx, ty + lh}, TextStyle::Caption, subColor);
    if (!lifted) {
        addHit({Hit::Kind::Open, rc, o.id, -1, mode != Mode::OnAxis});
        addHit({Hit::Kind::Done, {rc.x, rc.y, 46.f, rc.h}, o.id});
    }
}

void TimelineScreen::drawTopBar(ui::Renderer& r) {
    const float barBottom = viewport_.y + safe_.top + th::kTopBarHeight;
    r.fillRect({viewport_.x, viewport_.y, viewport_.w, barBottom - viewport_.y}, th::kSurface);
    r.fillRect({viewport_.x, barBottom - 1.f, viewport_.w, 1.f}, th::kDivider);
    const float cy = viewport_.y + safe_.top + th::kTopBarHeight / 2;
    const TimeMs today = core::timelineDayStart(app_.doc().now(), dayHour());
    std::string label = dayName(day_);
    if (day_ == today) label = "Dziś, " + label;
    else if (day_ == dayEnd(today)) label = "Jutro, " + label;
    else if (dayEnd(day_) == today) label = "Wczoraj, " + label;
    const float x = viewport_.x + safe_.left + th::kPad;
    const Rect info{viewport_.right() - safe_.right - 52.f, cy - 22.f, 44.f, 44.f};
    label = ui::ellipsize(r, label, TextStyle::BodyBold, info.x - 8.f - x);
    r.drawText(label, {x, cy - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold,
               day_ == today ? th::kPresentDeep : th::kText);
    widgets::infoButton(r, info);
    addHit({Hit::Kind::Info, info, id_});
}

void TimelineScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    safe_ = safe;
    hits_.clear();
    device_.clear();
    r.clear(th::kBackground);
    const float top = viewport.y + safe.top + th::kTopBarHeight;
    content_ = {viewport.x + safe.left, top, viewport.w - safe.left - safe.right, viewport.bottom() - top};
    const float laneW = std::clamp(content_.w * 0.42f, 130.f, 220.f);
    ax_ = content_.x + 10.f + laneW;
    x0_ = ax_ + 22.f;
    cardW_ = std::clamp(content_.right() - 12.f - x0_, 140.f, th::kWidgetWidth);
    const TimeMs now = app_.doc().now();
    if (!ready_) {
        ready_ = true;
        day_ = core::timelineDayStart(now, dayHour());
        top_ = std::clamp(static_cast<double>(now - 3 * core::kHourMs / 2), minTop(day_), maxTop(day_));
    }
    if (!panning_ && !animating_) top_ = std::clamp(top_, minTop(day_), maxTop(day_));

    r.pushClip(content_);
    drawBands(r);
    addHit({Hit::Kind::Free, content_, {}});
    const TimeMs viewTop = timeAt(content_.y), viewBottom = timeAt(content_.bottom());
    for (TimeMs d = core::timelineDayStart(viewTop, dayHour()); d < viewBottom; d = dayEnd(d)) drawDay(r, d);
    drawAxis(r);
    for (TimeMs d = core::timelineDayStart(viewTop, dayHour()); d < viewBottom; d = dayEnd(d)) drawDayLabel(r, d);
    layoutCards(r);
    for (const Card& c : cards_) drawCard(r, c, false);
    if (drag_ && drag_->moved) {
        for (const Card& c : cards_) {
            if (c.place.object->id != drag_->id) continue;
            Card lifted = c;
            const Vec2 p = drag_->finger - drag_->grab;
            lifted.rect = {p.x, p.y, drag_->size.x, drag_->size.y};
            ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);
            drawCard(faded, lifted, true);
        }
    }
    r.popClip();

    // Away from the next 24 hours: a round button back to the present.
    const bool below = viewBottom < now, above = viewTop > now + core::kDayMs;
    if (below || above) {
        const float cy = below ? viewport.bottom() - safe.bottom - th::kPad - kNowButtonR
                               : content_.y + th::kPad + kNowButtonR;
        const Vec2 c{content_.center().x, cy};
        widgets::circle(r, {c.x, c.y + 3.f}, kNowButtonR, th::kShadow.withAlpha(50));
        widgets::circle(r, c, kNowButtonR, th::kPresent);
        const float d = below ? 1.f : -1.f;  // pointing to where the present is
        r.drawLine({c.x, c.y - 9.f * d}, {c.x, c.y + 9.f * d}, 2.5f, th::kSurface);
        r.drawLine({c.x, c.y + 9.f * d}, {c.x - 7.f, c.y + 2.f * d}, 2.5f, th::kSurface);
        r.drawLine({c.x, c.y + 9.f * d}, {c.x + 7.f, c.y + 2.f * d}, 2.5f, th::kSurface);
        addHit({Hit::Kind::Now, {c.x - kNowButtonR - 6.f, c.y - kNowButtonR - 6.f, 2 * kNowButtonR + 12.f,
                                 2 * kNowButtonR + 12.f},
                {}});
    }
    drawTopBar(r);
    addHit({Hit::Kind::Fab, widgets::fab(r, viewport, safe), id_});
}

// ---- input -------------------------------------------------------------------------------

void TimelineScreen::createAt(Vec2 p) {
    core::Document& doc = app_.doc();
    const TimeMs t = timeAt(p.y), now = doc.now();
    if (t < now - 10 * core::kMinuteMs) {
        app_.showMessage("W przeszłości nie można nic dodać");
        return;
    }
    // In the present it moves with it right away; on a later day it waits for that day.
    const TimeMs end = dayEnd(core::timelineDayStart(now, dayHour()));
    const TimeMs anchor = t < end ? now : roundQuarter(t);
    float xo = std::max(0.f, p.x + camX_ - x0_ - cardW_ / 2);
    if (xo < cardW_ / 2) xo = 0.f;  // the first column
    App& app = app_;
    std::string when = widgets::whenLabel(core::Schedule{anchor, anchor, false}, now);
    if (when.rfind("jutro", 0) == 0) when.replace(0, 5, "jutra");
    when = t < end ? std::string("od teraz") : "od " + when;
    app.showActions("Nowe na osi czasu, " + when,
                    {Action{"Zadanie", [&app, anchor, xo] { app.createOnTimeline(ObjectKind::Task, anchor, xo); }},
                     Action{"Notatka", [&app, anchor, xo] { app.createOnTimeline(ObjectKind::Note, anchor, xo); }}});
}

void TimelineScreen::finishDrag() {
    const Drag d = *drag_;
    drag_.reset();
    if (!d.moved) return;
    core::Document& doc = app_.doc();
    const Object* o = doc.find(d.id);
    if (!o) return;
    const Vec2 tl = d.finger - d.grab;
    float xo = std::max(0.f, tl.x + camX_ - x0_);
    if (xo < 24.f) xo = 0.f;
    (void)doc.setPosition(d.id, {std::round(xo), 0.f});
    // Without a deadline it can go to a later day (or back to the present); never into the past.
    const Object* parent = doc.find(o->parent);
    const bool free = !o->schedule && !o->done &&
                      (o->id == core::kRootId || (parent && parent->kind == ObjectKind::Timeline));
    if (!free) return;
    const TimeMs now = doc.now();
    const TimeMs t = timeAt(tl.y);
    const TimeMs end = dayEnd(core::timelineDayStart(now, dayHour()));
    if (t >= end) {
        const TimeMs anchor = roundQuarter(t);
        (void)doc.setAnchor(d.id, anchor);
        app_.showMessage("Od " + widgets::whenLabel(core::Schedule{anchor, anchor, false}, now));
    } else if (t >= now - 10 * core::kMinuteMs) {
        if (o->anchorMs > now) (void)doc.setAnchor(d.id, now);  // back to the present
    }
}

void TimelineScreen::panBy(float dy, float dx) {
    const double lo = minTop(day_), hi = maxTop(day_);
    const float span = static_cast<float>((hi - lo) / msPerDp());
    if (!panning_) {  // where the finger takes over, as an unclamped distance
        panning_ = true;
        animating_ = false;
        velocity_ = 0.f;
        float d = static_cast<float>((top_ - lo) / msPerDp());
        if (d < 0.f) d /= kRubber;
        else if (d > span) d = span + (d - span) / kRubber;
        raw_ = d;
    }
    raw_ -= dy;
    float d = raw_;
    if (d < 0.f) d *= kRubber;  // past the day's edge the view follows only part of the way
    else if (d > span) d = span + (d - span) * kRubber;
    top_ = lo + static_cast<double>(d) * msPerDp();
    camX_ = std::clamp(camX_ - dx, 0.f, maxCamX_);
}

void TimelineScreen::releasePan(float velocityY) {
    if (!panning_) return;
    panning_ = false;
    const double lo = minTop(day_), hi = maxTop(day_);
    const float span = static_cast<float>((hi - lo) / msPerDp());
    const float excess = raw_ < 0.f ? raw_ : (raw_ > span ? raw_ - span : 0.f);
    if (excess != 0.f) {
        // Another day only for a firm pull (far enough, or a fast flick while past the edge).
        const int dir = excess > 0.f ? 1 : -1;
        const bool flick = std::fabs(velocityY) > 1800.f && std::fabs(excess) > 40.f && (velocityY < 0.f) == (dir > 0);
        if (std::fabs(excess) > kPageDist || flick) turnDay(dir);
        else startAt(day_, dir > 0 ? hi : lo);
        return;
    }
    velocity_ = -velocityY;  // a flick keeps going, but stops at the day's edge
}

void TimelineScreen::onGesture(const Gesture& g) {
    switch (g.type) {
        case Gesture::Type::Tap: {
            const auto hit = hitAt(g.pos);
            if (!hit) return;
            core::Document& doc = app_.doc();
            switch (hit->kind) {
                case Hit::Kind::Info: app_.openDetails(id_); break;
                case Hit::Kind::Fab: {
                    App& app = app_;
                    const TimeMs now = doc.now();
                    const TimeMs next = roundQuarter(now + 7 * core::kMinuteMs + 30'000);
                    app.showActions("Nowe od teraz",
                                    {Action{"Zadanie", [&app, now] { app.createOnTimeline(ObjectKind::Task, now, 0.f); }},
                                     Action{"Notatka", [&app, now] { app.createOnTimeline(ObjectKind::Note, now, 0.f); }},
                                     Action{"Wydarzenie", [&app, next] { app.createTimelineEvent(next); }}});
                    break;
                }
                case Hit::Kind::Now: showNow(); break;
                case Hit::Kind::Open: app_.navigateTo(hit->id); break;
                case Hit::Kind::Done:
                    if (const Object* o = doc.find(hit->id)) (void)doc.setDone(hit->id, !o->done);
                    break;
                case Hit::Kind::Lane: app_.createTimelineEvent(roundQuarter(timeAt(g.pos.y))); break;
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
            }
            break;
        }
        case Gesture::Type::LongPress: {
            const auto hit = hitAt(g.pos);
            if (!hit || (hit->kind != Hit::Kind::Open && hit->kind != Hit::Kind::Done)) return;
            for (const Card& c : cards_) {
                if (c.place.object->id != hit->id || c.place.mode == Mode::OnAxis) continue;
                animating_ = false;
                velocity_ = 0.f;
                drag_ = Drag{hit->id, g.pos - Vec2{c.rect.x, c.rect.y}, g.pos, {c.rect.w, c.rect.h}, false};
                return;
            }
            break;
        }
        case Gesture::Type::Drag:
            if (drag_) {
                drag_->finger = g.pos;
                drag_->moved = true;
            }
            break;
        case Gesture::Type::DragEnd:
            if (drag_) finishDrag();
            break;
        case Gesture::Type::Pan:
            if (!drag_) panBy(g.delta.y, g.delta.x);
            break;
        case Gesture::Type::PanEnd: releasePan(g.velocity.y); break;
        case Gesture::Type::Cancel:
            drag_.reset();
            releasePan(0.f);
            break;
        default: break;
    }
}

void TimelineScreen::onScroll(const ui::ScrollEvent& e) {
    if (e.zoom) return;
    animating_ = false;
    velocity_ = 0.f;
    const double lo = minTop(day_), hi = maxTop(day_);
    top_ -= static_cast<double>(e.dy) * msPerDp();
    // The wheel stops at the day's edge; pushing on there turns to the next day.
    if (top_ < lo || top_ > hi) {
        wheelOver_ += static_cast<float>((top_ < lo ? lo - top_ : top_ - hi) / msPerDp());
        const int dir = top_ < lo ? -1 : 1;
        top_ = std::clamp(top_, lo, hi);
        if (wheelOver_ > kPageDist) {
            wheelOver_ = 0.f;
            turnDay(dir);
        }
    } else {
        wheelOver_ = 0.f;
    }
}

void TimelineScreen::update(float dt) {
    if (animating_) {
        const double k = 1.0 - std::exp(-static_cast<double>(dt) * 10.0);
        top_ += (target_ - top_) * k;
        if (std::fabs(target_ - top_) < msPerDp() * 0.5) {
            top_ = target_;
            animating_ = false;
        }
    } else if (!panning_ && std::fabs(velocity_) > 5.f) {
        top_ += static_cast<double>(velocity_ * dt) * msPerDp();
        velocity_ *= std::pow(0.05f, dt);
        const double lo = minTop(day_), hi = maxTop(day_);
        if (top_ <= lo || top_ >= hi) velocity_ = 0.f;
        top_ = std::clamp(top_, lo, hi);
    } else if (!panning_) {
        velocity_ = 0.f;
    }
}

bool TimelineScreen::isAnimating() const { return animating_ || std::fabs(velocity_) > 5.f || drag_.has_value(); }

bool TimelineScreen::cancelDrag() {
    if (!drag_) return false;
    drag_.reset();
    return true;
}

}  // namespace drugie::app
