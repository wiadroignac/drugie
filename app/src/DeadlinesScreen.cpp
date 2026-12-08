#include "drugie/app/DeadlinesScreen.hpp"

#include <algorithm>

#include "drugie/app/App.hpp"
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
namespace th = theme;

namespace {
constexpr float kRowH = 52.f;
constexpr float kHeadH = 40.f;

std::string hhmm(TimeMs t) {
    const std::string s = core::formatLocalDateTime(t);
    std::string out = s.substr(s.size() - 5);
    return out[0] == '0' ? out.substr(1) : out;
}

std::string dayHeading(TimeMs day, TimeMs today) {
    const core::LocalDate d = core::localDate(day);
    std::string name = std::string(th::weekdayName(core::weekdayMondayFirst(d.year, d.month, d.day))) + ", " +
                       std::to_string(d.day) + " " + std::string(th::monthGenitive(d.month));
    if (d.year != core::localDate(today).year) name += " " + std::to_string(d.year);
    if (day == today) return "Dziś · " + name;
    if (day == core::nextMidnight(today)) return "Jutro · " + name;
    return name;
}
}  // namespace

void DeadlinesScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    hits_.clear();
    r.clear(th::kBackground);
    const core::Document& doc = app_.doc();
    const TimeMs now = doc.now();
    const TimeMs today = core::startOfLocalDay(now);
    const float top = viewport.y + safe.top + th::kTopBarHeight;
    scroller_.viewHeight = viewport.bottom() - top;
    const float x = viewport.x + safe.left + th::kPad;
    const float w = viewport.w - safe.left - safe.right - 2 * th::kPad;
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    const Rect visible{viewport.x, top, viewport.w, scroller_.viewHeight};
    r.pushClip(visible);
    float y = top + th::kPad - scroller_.offset;

    std::vector<const Object*> items = core::deadlines(doc, now);
    const auto isLate = [now](const Object* o) {
        const core::Schedule& s = *o->schedule;
        return o->kind == ObjectKind::Task && !o->done &&
               (s.allDay ? core::nextMidnight(core::startOfLocalDay(s.startMs)) <= now : s.startMs < now);
    };
    std::stable_partition(items.begin(), items.end(), isLate);
    if (items.empty()) {
        r.drawText("Brak terminów", {x, y + 8.f}, TextStyle::Body, th::kTextMuted);
        y += 40.f;
    }
    // Overdue first, then day by day.
    std::string heading;
    for (const Object* o : items) {
        const core::Schedule& s = *o->schedule;
        const bool late = isLate(o);
        const std::string h = late ? std::string("Zaległe") : dayHeading(core::startOfLocalDay(s.startMs), today);
        if (h != heading) {
            heading = h;
            r.drawText(h, {x + 4.f, y + kHeadH - lh - 6.f}, TextStyle::BodyBold, late ? th::kDanger : th::kText);
            y += kHeadH;
        }
        const Rect row{x, y, w, kRowH - 6.f};
        r.fillRoundedRect(row.translated(0, 2), 12.f, th::kShadow);
        r.fillRoundedRect(row, 12.f, th::kSurface);
        r.fillRoundedRect({row.x + 6.f, row.y + 8.f, 4.f, row.h - 16.f}, 2.f, th::kindColor(o->kind));
        float tx = row.x + 18.f;
        if (o->kind == ObjectKind::Task) {
            const Rect box{tx, row.center().y - 11.f, 22.f, 22.f};
            widgets::checkbox(r, box, o->done, th::kindColor(ObjectKind::Task));
            hits_.push_back({Hit::Kind::Done, Rect{row.x, row.y, 50.f, row.h}.intersection(visible), o->id});
            tx = box.right() + 10.f;
        }
        const std::string when = late ? widgets::whenLabel(s, now) : (s.allDay ? std::string("cały dzień") : hhmm(s.startMs));
        const float ww = std::max(64.f, r.measureText(when, TextStyle::Caption).x + 10.f);
        r.drawText(when, {row.right() - 12.f - ww + 10.f, row.center().y - capH / 2}, TextStyle::Caption,
                   late ? th::kDanger : th::kTextMuted);
        const std::string title = ui::ellipsize(r, widgets::titleOf(*o), TextStyle::Body, row.right() - 12.f - ww - tx);
        r.drawText(title, {tx, row.center().y - lh / 2}, TextStyle::Body, o->done ? th::kTextMuted : th::kText);
        if (o->done) r.fillRect({tx, row.center().y, r.measureText(title, TextStyle::Body).x, 1.5f}, th::kTextMuted);
        if (const Rect hr = row.intersection(visible); hr.w > 0 && hr.h > 0) hits_.insert(hits_.begin(), {Hit::Kind::Open, hr, o->id});
        y += kRowH;
    }
    scroller_.contentHeight = y + scroller_.offset - top + th::kPad + safe.bottom;
    scroller_.clamp();
    r.popClip();

    // Top bar: back to the timeline.
    const float barBottom = top;
    r.fillRect({viewport.x, viewport.y, viewport.w, barBottom - viewport.y}, th::kSurface);
    r.fillRect({viewport.x, barBottom - 1.f, viewport.w, 1.f}, th::kDivider);
    const float cy = viewport.y + safe.top + th::kTopBarHeight / 2;
    const Rect back{viewport.x + safe.left + 4.f, cy - 22.f, 44.f, 44.f};
    widgets::chevronLeft(r, back.center(), th::kText);
    r.drawText("Terminy", {back.right() + 4.f, cy - r.lineHeight(TextStyle::BodyBold) / 2}, TextStyle::BodyBold,
               th::kText);
    hits_.push_back({Hit::Kind::Back, back, {}});
}

void DeadlinesScreen::onGesture(const Gesture& g) {
    switch (g.type) {
        case Gesture::Type::Tap:
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
                if (!it->rect.contains(g.pos)) continue;
                core::Document& doc = app_.doc();
                switch (it->kind) {
                    case Hit::Kind::Back: app_.back(); break;
                    case Hit::Kind::Open: app_.navigateTo(it->id); break;
                    case Hit::Kind::Done:
                        if (const Object* o = doc.find(it->id)) (void)doc.setDone(it->id, !o->done);
                        break;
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
