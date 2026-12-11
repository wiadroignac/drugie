#include "drugie/app/TimetableScreen.hpp"

#include <algorithm>
#include <cmath>

#include "drugie/app/App.hpp"
#include "drugie/app/CanvasScreen.hpp"
#include "drugie/app/EventLane.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/TextLayout.hpp"

namespace drugie::app {

using core::Object;
using core::ObjectKind;
using core::TimeMs;
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
using ui::Vec2;
namespace th = theme;

namespace {
constexpr float kDayHeader = 44.f;
constexpr float kDayGap = 18.f;
constexpr float kLaneW = 170.f;
constexpr float kAxisGap = 30.f;
constexpr float kCardH = 64.f;
}  // namespace

TimetableScreen::TimetableScreen(App& app, core::ObjectId id)
    : Screen(app, std::move(id)), canvas_(std::make_unique<CanvasScreen>(app, id_)) {}

TimetableScreen::~TimetableScreen() = default;

void TimetableScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    hits_.clear();
    r.clear(th::kBackground);
    const core::Document& doc = app_.doc();
    const Object* tt = doc.find(id_);
    if (!tt) return;
    const float top = viewport.y + safe.top + th::kTopBarHeight;
    const Rect content{viewport.x + safe.left, top, viewport.w - safe.left - safe.right, viewport.bottom() - top};
    scroller_.viewHeight = content.h;
    const int days = core::cycleDaysOf(*tt);
    const TimeMs base = core::timetableStart(*tt);
    const core::LocalDate bd = core::localDate(base);
    const float ax = content.x + 10.f + kLaneW;
    const float x0 = ax + kAxisGap;
    const float cardW = std::clamp(content.right() - 12.f - x0, 140.f, th::kWidgetWidth);
    const float dayH = kDayHeader + 24.f * kHourH;
    const float capH = r.lineHeight(TextStyle::Caption);

    r.pushClip(content);
    r.fillRect(content, th::kFutureBand);
    canvas_->beginEmbedded(content, {content.x, content.y}, 1.f);
    canvas_->cardNotes.clear();
    hits_.push_back({Hit::Kind::Free, content, {}, -1});
    const auto children = doc.children(id_);
    float y = content.y + th::kPad - scroller_.offset;
    for (int i = 0; i < days; ++i, y += dayH + kDayGap) {
        if (y > content.bottom() || y + dayH < content.y) continue;  // off screen
        const TimeMs dayStart = core::localTime(bd.year, bd.month, bd.day + i);
        const TimeMs dayEnd = core::localTime(bd.year, bd.month, bd.day + i + 1);
        const float y0 = y + kDayHeader;  // 0:00
        const auto yOf = [&](TimeMs t) {
            return y0 + static_cast<float>(static_cast<double>(t - dayStart) / core::kHourMs) * kHourH;
        };
        // The day: its name, a dot at its start, the axis with hours.
        const core::LocalDate d = core::localDate(dayStart);
        const std::string name = "Dzień " + std::to_string(i + 1) + " · " +
                                 std::string(th::weekdayName(core::weekdayMondayFirst(d.year, d.month, d.day)));
        r.drawText(name, {content.x + 14.f, y + kDayHeader / 2 - r.lineHeight(TextStyle::BodyBold) / 2},
                   TextStyle::BodyBold, th::kText);
        hits_.push_back({Hit::Kind::Free, {x0 - 12.f, y0, content.right() - x0 + 12.f, 24.f * kHourH}, {}, i, y0});
        hits_.push_back({Hit::Kind::Lane, {content.x, y0, ax + 12.f - content.x, 24.f * kHourH}, {}, i, y0});
        r.drawLine({ax, y0}, {ax, y0 + 24.f * kHourH}, 2.f, th::kFutureInk.withAlpha(170));
        widgets::circle(r, {ax, y0}, 5.f, th::kTextMuted);
        for (int h = 1; h < 24; ++h) {
            const float ty = y0 + static_cast<float>(h) * kHourH;
            r.drawLine({ax + 4.f, ty}, {ax + 10.f, ty}, 1.5f, th::kFutureInk.withAlpha(170));
            r.drawTextScaled(std::to_string(h), {ax + 14.f, ty - capH * 0.62f / 2}, TextStyle::Caption,
                             th::kTextMuted.withAlpha(190), 0.62f);
        }
        // Its events (as real times of the first cycle, for their labels) and tasks.
        std::vector<lane::Span> spans;
        std::vector<std::pair<const Object*, TimeMs>> tasks;
        for (const Object* k : children) {
            if (!k->schedule || k->schedule->startMs / core::kDayMs != i) continue;
            const TimeMs s = core::timetableTime(base, k->schedule->startMs);
            const TimeMs e = s + std::max<TimeMs>(0, k->schedule->endMs - k->schedule->startMs);
            if (k->kind == ObjectKind::Event) spans.push_back({s, e, widgets::titleOf(*k), th::kindColor(ObjectKind::Event), k->id});
            else tasks.emplace_back(k, s);
        }
        std::stable_sort(spans.begin(), spans.end(), [](const lane::Span& a, const lane::Span& b) {
            return a.start != b.start ? a.start < b.start : a.end > b.end;
        });
        lane::drawTimed(
            r, spans, dayStart, dayEnd, yOf, yOf, ax - kLaneW, ax - 10.f, [](const lane::Span&) { return 1.f; },
            [&](const lane::Span& s, const Rect& area) { hits_.push_back({Hit::Kind::Open, area, s.id}); });
        float nextTop = -1e9f;
        for (const auto& [t, s] : tasks) {
            const float ty = yOf(s);
            const Rect card{x0, std::max(ty - kCardH / 2, nextTop), cardW, kCardH};
            r.drawLine({ax, ty}, {card.x, card.center().y}, 1.5f, th::kTextMuted);
            widgets::circle(r, {ax, ty}, 3.5f, th::kTextMuted);
            canvas_->cardNotes[t->id] = {widgets::cycleClock(t->schedule->startMs), th::kTextMuted};
            canvas_->drawEmbedded(r, *t, card, false, false);
            hits_.push_back({Hit::Kind::Open, card, t->id});
            nextTop = card.bottom() + 8.f;
        }
    }
    scroller_.contentHeight = static_cast<float>(days) * (dayH + kDayGap) + th::kPad + safe.bottom;
    scroller_.clamp();
    r.popClip();

    // Top bar: back, the name and its length, details.
    r.fillRect({viewport.x, viewport.y, viewport.w, top - viewport.y}, th::kSurface);
    r.fillRect({viewport.x, top - 1.f, viewport.w, 1.f}, th::kDivider);
    const float cy = viewport.y + safe.top + th::kTopBarHeight / 2;
    const Rect back{viewport.x + safe.left + 4.f, cy - 22.f, 44.f, 44.f};
    widgets::chevronLeft(r, back.center(), th::kText);
    hits_.push_back({Hit::Kind::Back, back, {}});
    const Rect info{viewport.right() - safe.right - 52.f, cy - 22.f, 44.f, 44.f};
    widgets::infoButton(r, info);
    hits_.push_back({Hit::Kind::Info, info, id_});
    const std::string title = widgets::titleOf(*tt) + " · " + std::to_string(days) + " dni";
    r.drawText(ui::ellipsize(r, title, TextStyle::BodyBold,
                             safe.clearRight(cy - 14.f, cy + 14.f, info.x - 8.f) - back.right() - 4.f),
               {back.right() + 4.f, cy - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold, th::kText);
}

void TimetableScreen::onGesture(const Gesture& g) {
    switch (g.type) {
        case Gesture::Type::Tap:
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
                if (!it->rect.contains(g.pos)) continue;
                switch (it->kind) {
                    case Hit::Kind::Back: app_.back(); break;
                    case Hit::Kind::Info: app_.openDetails(id_); break;
                    case Hit::Kind::Open: app_.navigateTo(it->id); break;
                    case Hit::Kind::Lane:
                    case Hit::Kind::Free: {
                        if (it->day < 0) return;
                        // To a quarter of an hour.
                        const float hours = std::clamp((g.pos.y - it->top) / kHourH, 0.f, 23.75f);
                        const TimeMs minutes = static_cast<TimeMs>(std::floor(hours * 4.f)) * 15;
                        const TimeMs rel = it->day * core::kDayMs + minutes * core::kMinuteMs;
                        app_.createTimetableItem(id_, it->kind == Hit::Kind::Lane ? ObjectKind::Event : ObjectKind::Task,
                                                 rel);
                        break;
                    }
                }
                return;
            }
            break;
        case Gesture::Type::Pan: scroller_.pan(g.delta.y); break;
        case Gesture::Type::PanEnd: scroller_.fling(g.velocity.y); break;
        default: break;
    }
}

}  // namespace drugie::app
