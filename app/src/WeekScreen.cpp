#include "drugie/app/WeekScreen.hpp"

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
using ui::Gesture;
using ui::Rect;
using ui::TextStyle;
namespace th = theme;

namespace {
constexpr float kDayHeader = 38.f;
constexpr float kLineH = 24.f;
constexpr float kCardGap = 10.f;
constexpr std::size_t kMaxLines = 6;

std::string hhmm(core::TimeMs t) {
    const std::string s = core::formatLocalDateTime(t);
    return s.substr(s.size() - 5);
}
}  // namespace

core::TimeMs WeekScreen::weekStart() const {
    const core::LocalDate d = core::localDate(app_.doc().now());
    const int wd = core::weekdayMondayFirst(d.year, d.month, d.day);
    return core::localTime(d.year, d.month, d.day - wd + 7 * weekOffset_);
}

std::vector<WeekScreen::Line> WeekScreen::linesOf(core::TimeMs dayStart) {
    const core::Document& doc = app_.doc();
    const core::TimeMs dayEnd = core::nextMidnight(dayStart);
    std::vector<Line> out;
    const core::TimeMs ws = weekStart();
    for (const ui::DeviceEvent& e : app_.deviceEvents(ws, core::localTime(core::localDate(ws).year,
                                                                          core::localDate(ws).month,
                                                                          core::localDate(ws).day + 7))) {
        if (e.startMs >= dayEnd || std::max(e.endMs, e.startMs + 1) <= dayStart) continue;
        out.push_back({e.startMs, e.allDay, e.title, e.color.a ? e.color : th::kTextMuted, false, {}});
    }
    if (const Object* day = core::dayOf(doc, dayStart)) {
        for (const Object* e : doc.children(day->id))
            if (e->kind == ObjectKind::Event && e->schedule)
                out.push_back({e->schedule->startMs, e->schedule->allDay, widgets::titleOf(*e),
                               th::kindColor(ObjectKind::Event), false, e->id});
    }
    for (const Object* t : core::tasksOnDay(doc, dayStart))
        out.push_back({t->schedule->startMs, t->schedule->allDay, widgets::titleOf(*t),
                       th::kindColor(ObjectKind::Task), t->done, t->id});
    std::stable_sort(out.begin(), out.end(), [](const Line& a, const Line& b) {
        if (a.allDay != b.allDay) return a.allDay;
        return a.start < b.start;
    });
    return out;
}

void WeekScreen::render(ui::Renderer& r, const Rect& viewport, const ui::Insets& safe) {
    viewport_ = viewport;
    hits_.clear();
    r.clear(th::kBackground);
    const core::Document& doc = app_.doc();
    const core::TimeMs now = doc.now();
    const core::TimeMs today = core::startOfLocalDay(now);
    const core::TimeMs ws = weekStart();
    const core::LocalDate w0 = core::localDate(ws);

    contentTop_ = viewport.y + safe.top + th::kTopBarHeight;
    scroller_.viewHeight = viewport.bottom() - contentTop_;
    const float x = viewport.x + safe.left + th::kPad;
    const float w = viewport.w - safe.left - safe.right - 2 * th::kPad;
    const float lh = r.lineHeight(TextStyle::Body), capH = r.lineHeight(TextStyle::Caption);
    r.pushClip({viewport.x, contentTop_, viewport.w, scroller_.viewHeight});
    float y = contentTop_ + th::kPad - scroller_.offset;

    // Week switcher: ‹  8 – 14 grudnia  ›
    {
        const core::LocalDate w6 = core::localDate(core::localTime(w0.year, w0.month, w0.day + 6));
        std::string range = std::to_string(w0.day);
        if (w0.month != w6.month) range += " " + std::string(th::monthGenitive(w0.month));
        range += " – " + std::to_string(w6.day) + " " + std::string(th::monthGenitive(w6.month));
        if (w6.year != core::localDate(now).year) range += " " + std::to_string(w6.year);
        const Rect row{x, y, w, 44.f};
        const Rect prev{row.x, row.y, 44.f, 44.f}, next{row.right() - 44.f, row.y, 44.f, 44.f};
        widgets::chevronLeft(r, prev.center(), th::kText);
        widgets::arrow(r, next.center(), true, th::kText);
        widgets::centeredText(r, row, range, TextStyle::BodyBold, th::kText);
        hits_.push_back({Hit::Kind::Prev, prev, 0});
        hits_.push_back({Hit::Kind::Next, next, 0});
        y += row.h + 4.f;
        if (weekOffset_ != 0) {
            const Rect pill{row.center().x - 40.f, y, 80.f, 28.f};
            r.fillRoundedRect(pill, 14.f, th::kSurfaceAlt);
            widgets::centeredText(r, pill, "Dziś", TextStyle::Caption, th::kAccent);
            hits_.push_back({Hit::Kind::Today, pill.inset(-4.f), 0});
            y += pill.h + 8.f;
        }
    }

    for (int i = 0; i < 7; ++i) {
        const core::TimeMs day = core::localTime(w0.year, w0.month, w0.day + i);
        const core::LocalDate d = core::localDate(day);
        const auto lines = linesOf(day);
        const std::size_t shown = std::min(lines.size(), kMaxLines);
        const bool more = lines.size() > kMaxLines;
        const float h = kDayHeader + static_cast<float>(shown + (more ? 1 : 0)) * kLineH + (lines.empty() ? 0.f : 8.f);
        const Rect card{x, y, w, h};
        const bool isToday = day == today, past = day < today;
        r.fillRoundedRect(card.translated(0, 2), th::kRadius, th::kShadow);
        r.fillRoundedRect(card, th::kRadius, past ? th::kWeekend : th::kSurface);
        if (isToday) r.fillRoundedRect({card.x, card.y, 5.f, card.h}, 2.5f, th::kAccent);

        const std::string name = std::string(th::weekdayName(i)) + ", " + std::to_string(d.day) + " " +
                                 std::string(th::monthGenitive(d.month));
        r.drawText(name, {card.x + 16.f, card.y + kDayHeader / 2 - lh / 2}, TextStyle::BodyBold,
                   isToday ? th::kAccent : (i >= 5 ? th::kTextMuted : th::kText));
        // Things placed on the day's canvas besides its events.
        if (const Object* dobj = core::dayOf(doc, day)) {
            std::size_t n = 0;
            for (const Object* k : doc.children(dobj->id)) n += k->kind != ObjectKind::Event;
            if (n) {
                const std::string c = th::elementCount(n);
                const float cw = r.measureText(c, TextStyle::Caption).x;
                r.drawText(c, {card.right() - 14.f - cw, card.y + kDayHeader / 2 - capH / 2}, TextStyle::Caption,
                           th::kTextMuted);
            }
        }
        float ly = card.y + kDayHeader;
        for (std::size_t k = 0; k < shown; ++k) {
            const Line& l = lines[k];
            r.fillRoundedRect({card.x + 16.f, ly + 5.f, 4.f, kLineH - 10.f}, 2.f, l.color);
            const std::string when = l.allDay ? "cały dzień" : hhmm(l.start);
            r.drawText(when, {card.x + 28.f, ly + kLineH / 2 - capH / 2}, TextStyle::Caption, th::kTextMuted);
            const float tx = card.x + 28.f + 74.f;
            const std::string text = ui::ellipsize(r, l.text, TextStyle::Body, card.right() - 12.f - tx);
            r.drawText(text, {tx, ly + kLineH / 2 - lh / 2}, TextStyle::Body, l.done ? th::kTextMuted : th::kText);
            if (l.done) r.fillRect({tx, ly + kLineH / 2, r.measureText(text, TextStyle::Body).x, 1.5f}, th::kTextMuted);
            ly += kLineH;
        }
        if (more)
            r.drawText("+ " + std::to_string(lines.size() - shown) + " więcej", {card.x + 28.f, ly + kLineH / 2 - capH / 2},
                       TextStyle::Caption, th::kTextMuted);
        const Rect visible{viewport.x, contentTop_, viewport.w, scroller_.viewHeight};
        if (const Rect hr = card.intersection(visible); hr.w > 0 && hr.h > 0) hits_.push_back({Hit::Kind::Day, hr, day});
        y += h + kCardGap;
    }
    scroller_.contentHeight = y + scroller_.offset - contentTop_ + th::kPad + safe.bottom;
    scroller_.clamp();
    r.popClip();

    // Top bar: title, the switch to the canvas, details (the fade setting).
    widgets::topBar(r, doc, id_, viewport, safe, app_.canGoBack(), 150.f);
    const float cy = viewport.y + safe.top + th::kTopBarHeight / 2;
    const Rect info{viewport.right() - safe.right - 52.f, cy - 22.f, 44.f, 44.f};
    widgets::infoButton(r, info);
    hits_.push_back({Hit::Kind::Info, info, 0});
    hits_.push_back({Hit::Kind::Mode, widgets::modeButton(r, info.x - 4.f, cy, false), 0});
    if (app_.canGoBack())
        hits_.push_back({Hit::Kind::Back, {viewport.x + safe.left + 4.f, cy - 22.f, 44.f, 44.f}, 0});
}

void WeekScreen::onGesture(const Gesture& g) {
    switch (g.type) {
        case Gesture::Type::Tap: {
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
                if (!it->rect.contains(g.pos)) continue;
                switch (it->kind) {
                    case Hit::Kind::Back: app_.back(); break;
                    case Hit::Kind::Info: app_.openDetails(id_); break;
                    case Hit::Kind::Mode: app_.showWeek(false); break;
                    case Hit::Kind::Prev: --weekOffset_; break;
                    case Hit::Kind::Next: ++weekOffset_; break;
                    case Hit::Kind::Today: weekOffset_ = 0; break;
                    case Hit::Kind::Day: app_.openDay(it->day); break;
                }
                return;
            }
            break;
        }
        case Gesture::Type::Pan: scroller_.pan(g.delta.y); break;
        case Gesture::Type::PanEnd: scroller_.fling(g.velocity.y); break;
        default: break;
    }
}

void WeekScreen::onScroll(const ui::ScrollEvent& e) { scroller_.pan(e.dy); }

}  // namespace drugie::app
