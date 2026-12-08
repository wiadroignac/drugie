#include "drugie/app/CalendarScreen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "drugie/app/App.hpp"
#include "drugie/app/Theme.hpp"
#include "drugie/app/Widgets.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"
#include "drugie/ui/AlphaRenderer.hpp"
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
constexpr float kNavH = 48.f;
constexpr float kWeekdayH = 22.f;
constexpr float kChipH = 17.f;
constexpr float kChipScale = 0.82f;
constexpr float kAgendaRowH = 48.f;

std::string clock(core::TimeMs t) {
    const core::TimeMs m = (t - core::startOfLocalDay(t)) / core::kMinuteMs;
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d:%02d", static_cast<int>(m / 60), static_cast<int>(m % 60));
    return buf;
}

std::vector<const Object*> eventsOn(const core::Document& doc, const ObjectId& cal, core::TimeMs day) {
    std::vector<const Object*> out;
    const core::LocalDate d = core::localDate(day);
    // Its own tasks and those of the calendars above it / chosen below it.
    for (const Object* t : core::calendarTasks(doc, cal)) {
        if (core::localDate(t->schedule->startMs) == d) out.push_back(t);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Object* a, const Object* b) { return a->schedule->startMs < b->schedule->startMs; });
    return out;
}
}  // namespace

CalendarScreen::CalendarScreen(App& app, ObjectId id) : Screen(app, std::move(id)) {
    const core::TimeMs now = app_.doc().now();
    const core::LocalDate d = core::localDate(now);
    year_ = d.year;
    month_ = d.month;
    selected_ = core::startOfLocalDay(now);
}

void CalendarScreen::shiftMonth(int delta) {
    const core::LocalDate d = core::localDate(core::localTime(year_, month_ + delta, 1, 12));
    year_ = d.year;
    month_ = d.month;
    // Keep the selected day inside the shown month.
    const core::LocalDate sel = core::localDate(selected_);
    if (sel.year != year_ || sel.month != month_) {
        const core::LocalDate today = core::localDate(app_.doc().now());
        const int day = today.year == year_ && today.month == month_ ? today.day : 1;
        selected_ = core::localTime(year_, month_, day);
    }
    agenda_.offset = 0.f;
}

void CalendarScreen::addHit(Hit::Kind kind, const Rect& rect, ObjectId id, core::TimeMs day) {
    hits_.push_back({kind, rect, std::move(id), day});
}

std::optional<CalendarScreen::Hit> CalendarScreen::hitTest(Vec2 p) const {
    for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
        if (it->rect.contains(p)) return *it;
    }
    return std::nullopt;
}

void CalendarScreen::drawEventChip(ui::Renderer& r, const Object& t, const Rect& rect, bool lifted) {
    const ui::Color cc = th::kindColor(ObjectKind::Calendar);
    if (lifted) r.fillRoundedRect(rect.translated(0, 4).inset(-2.f), 6.f, th::kShadow.withAlpha(80));
    const bool foreign = t.parent != id_;  // from another calendar: paler, with a side bar
    r.fillRoundedRect(rect, 4.f, lifted ? cc : (t.done ? th::kSurfaceAlt : cc.withAlpha(foreign ? 20 : 45)));
    if (foreign && !lifted) r.fillRoundedRect({rect.x, rect.y, 2.5f, rect.h}, 1.f, cc.withAlpha(160));
    const float maxW = (rect.w - 6.f) / kChipScale;
    const std::string title = ui::ellipsize(r, widgets::titleOf(t), TextStyle::Caption, maxW);
    const float lh = r.lineHeight(TextStyle::Caption) * kChipScale;
    r.drawTextScaled(title, {rect.x + 3.f, rect.center().y - lh / 2}, TextStyle::Caption,
                     lifted ? th::kSurface : (t.done ? th::kTextMuted : th::kText), kChipScale);
}

void CalendarScreen::render(ui::Renderer& r, const Rect& vp, const ui::Insets& safe) {
    viewport_ = vp;
    hits_.clear();
    cells_.clear();
    r.clear(th::kBackground);
    const Object* cal = app_.doc().find(id_);
    if (!cal) return;
    core::Document& doc = app_.doc();

    const float top = vp.y + safe.top + th::kTopBarHeight;
    const float x = vp.x + safe.left + 8.f;
    const float w = vp.w - safe.left - safe.right - 16.f;

    // Month navigation.
    const float navY = top + 4.f;
    const Rect prev{x, navY, 48.f, kNavH - 8.f};
    const Rect next{x + w - 48.f, navY, 48.f, kNavH - 8.f};
    widgets::chevronLeft(r, prev.center(), th::kText);
    r.drawLine({next.center().x - 4.f, next.center().y - 8.f}, {next.center().x + 4.f, next.center().y}, 2.5f, th::kText);
    r.drawLine({next.center().x + 4.f, next.center().y}, {next.center().x - 4.f, next.center().y + 8.f}, 2.5f, th::kText);
    std::string title = std::string(th::monthName(month_)) + " " + std::to_string(year_);
    if (!title.empty()) title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
    const Rect titleRect{prev.right(), navY, next.x - prev.right(), kNavH - 8.f};
    widgets::centeredText(r, titleRect, title, TextStyle::BodyBold, th::kText);
    addHit(Hit::Kind::PrevMonth, prev);
    addHit(Hit::Kind::NextMonth, next);
    addHit(Hit::Kind::Today, titleRect);

    // Weekday header.
    const float cw = w / 7.f;
    float y = top + kNavH;
    for (int i = 0; i < 7; ++i) {
        widgets::centeredText(r, {x + cw * static_cast<float>(i), y, cw, kWeekdayH}, th::weekdayShort(i),
                              TextStyle::Caption, th::kTextMuted);
    }
    y += kWeekdayH;

    // Grid.
    const int first = core::weekdayMondayFirst(year_, month_, 1);
    const int days = core::daysInMonth(year_, month_);
    const int rows = (first + days + 6) / 7;
    const float available = vp.bottom() - safe.bottom - y;
    const float cellH = std::clamp(available * 0.62f / static_cast<float>(rows), 54.f, 104.f);
    grid_ = {x, y, w, cellH * static_cast<float>(rows)};
    r.fillRoundedRect(grid_, 12.f, th::kSurface);
    // Weekends: a subtle shade instead of coloured numbers (Sunday's corner follows the rounding).
    r.fillRect({x + 5.f * cw, y, cw, grid_.h}, th::kWeekend);
    r.fillRect({x + 6.f * cw, y, cw, grid_.h - 12.f}, th::kWeekend);
    r.fillRect({x + 6.f * cw, grid_.bottom() - 12.f, cw - 12.f, 12.f}, th::kWeekend);
    r.fillRoundedRect({grid_.right() - 24.f, grid_.bottom() - 24.f, 24.f, 24.f}, 12.f, th::kWeekend);
    const core::LocalDate today = core::localDate(doc.now());
    const core::LocalDate sel = core::localDate(selected_);
    const float capH = r.lineHeight(TextStyle::Caption);
    for (int d = 1; d <= days; ++d) {
        const int cell = first + d - 1;
        const Rect c{x + cw * static_cast<float>(cell % 7), y + cellH * static_cast<float>(cell / 7), cw, cellH};
        const core::TimeMs dayStart = core::localTime(year_, month_, d);
        cells_.push_back({dayStart, c});
        const bool isSel = sel.year == year_ && sel.month == month_ && sel.day == d;
        const bool isTarget = drag_ && drag_->zone == widgets::DropZone::None && drag_->targetDay == dayStart;
        if (isTarget) r.fillRect(c, th::kAccent.withAlpha(60));
        else if (isSel) r.fillRect(c, th::kAccent.withAlpha(22));
        const bool isToday = today.year == year_ && today.month == month_ && today.day == d;
        const std::string num = std::to_string(d);
        const Vec2 ns = r.measureText(num, TextStyle::Caption);
        const Vec2 nc{c.x + 4.f + 10.f, c.y + 3.f + 10.f};
        if (isToday) widgets::circle(r, nc, 10.f, th::kAccent);
        r.drawText(num, {nc.x - ns.x / 2, nc.y - capH / 2}, TextStyle::Caption,
                   isToday ? th::kSurface : th::kText);
        addHit(Hit::Kind::Day, c, {}, dayStart);

        const auto events = eventsOn(doc, id_, dayStart);
        const float chipsTop = c.y + 26.f;
        const int fit = std::max(0, static_cast<int>((c.bottom() - 2.f - chipsTop) / (kChipH + 2.f)));
        const int n = static_cast<int>(events.size());
        const int shown = n > fit ? std::max(0, fit - 1) : n;
        for (int i = 0; i < shown; ++i) {
            const Object& t = *events[static_cast<std::size_t>(i)];
            const Rect chip{c.x + 2.f, chipsTop + static_cast<float>(i) * (kChipH + 2.f), c.w - 4.f, kChipH};
            if (drag_ && drag_->task == t.id) {
                r.fillRoundedRect(chip, 4.f, th::kSurfaceAlt);
                continue;
            }
            drawEventChip(r, t, chip, false);
            addHit(Hit::Kind::Event, chip, t.id, dayStart);
        }
        if (n > shown) {
            const std::string more = "+" + std::to_string(n - shown);
            r.drawTextScaled(more, {c.x + 4.f, chipsTop + static_cast<float>(shown) * (kChipH + 2.f)},
                             TextStyle::Caption, th::kTextMuted, kChipScale);
        }
    }
    // Grid lines.
    for (int i = 1; i < 7; ++i) r.fillRect({x + cw * static_cast<float>(i), y, 1.f, grid_.h}, th::kDivider);
    for (int i = 1; i < rows; ++i) r.fillRect({x, y + cellH * static_cast<float>(i), w, 1.f}, th::kDivider);

    // Agenda of the selected day.
    const float agTop = grid_.bottom() + 10.f;
    agendaRect_ = {x, agTop, w, vp.bottom() - safe.bottom - agTop};
    const int wd = core::weekdayMondayFirst(sel.year, sel.month, sel.day);
    const std::string heading = std::string(th::weekdayName(wd)) + ", " + std::to_string(sel.day) + " " +
                                std::string(th::monthGenitive(sel.month));
    r.drawText(heading, {x + 8.f, agTop}, TextStyle::BodyBold, th::kText);
    const float listTop = agTop + r.lineHeight(TextStyle::BodyBold) + 8.f;
    const Rect list{x, listTop, w, std::max(0.f, vp.bottom() - safe.bottom - listTop)};
    agenda_.viewHeight = list.h;
    const auto events = eventsOn(doc, id_, selected_);
    r.pushClip(list);
    float ry = list.y - agenda_.offset;
    for (const Object* t : events) {
        const Rect row{x, ry, w - th::kFabSize - 16.f, kAgendaRowH - 6.f};
        if (row.bottom() > list.y && row.y < list.bottom()) {
            r.fillRoundedRect(row, 10.f, drag_ && drag_->task == t->id ? th::kSurfaceAlt : th::kSurface);
            r.drawText(clock(t->schedule->startMs), {row.x + 12.f, row.center().y - capH / 2}, TextStyle::Caption,
                       th::kTextMuted);
            const float tx = row.x + 60.f;
            const std::string name = ui::ellipsize(r, widgets::titleOf(*t), TextStyle::Body, row.right() - 52.f - tx);
            r.drawText(name, {tx, row.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body,
                       t->done ? th::kTextMuted : th::kText);
            const Rect box{row.right() - 36.f, row.center().y - 11.f, 22.f, 22.f};
            widgets::checkbox(r, box, t->done, th::kindColor(ObjectKind::Calendar));
            const Rect visible = row.intersection(list);
            addHit(Hit::Kind::Event, visible, t->id, selected_);
            addHit(Hit::Kind::EventDone, Rect{row.right() - 48.f, row.y, 48.f, row.h}.intersection(list), t->id,
                   selected_);
        }
        ry += kAgendaRowH;
    }
    const Rect add{x, ry, w - th::kFabSize - 16.f, kAgendaRowH - 6.f};
    if (add.bottom() > list.y && add.y < list.bottom()) {
        r.fillRoundedRect(add, 10.f, th::kSurfaceAlt);
        r.drawText(events.empty() ? "+  Dodaj wydarzenie w tym dniu" : "+  Dodaj wydarzenie",
                   {add.x + 12.f, add.center().y - r.lineHeight(TextStyle::Body) / 2}, TextStyle::Body, th::kAccent);
        addHit(Hit::Kind::AddEvent, add.intersection(list), {}, selected_);
    }
    r.popClip();
    agenda_.contentHeight = ry + kAgendaRowH - list.y + agenda_.offset;
    agenda_.clamp();

    if (drag_) {
        if (const Object* t = doc.find(drag_->task)) {
            const Vec2 p = drag_->finger - drag_->grab;
            ui::AlphaRenderer faded(r, widgets::kDraggedOpacity);  // see-through: the day under it shows
            drawEventChip(faded, *t, {p.x, p.y, drag_->size.x, drag_->size.y}, true);
        }
    }

    const Rect back = widgets::topBar(r, doc, id_, vp, safe, app_.canGoBack(), 48.f);
    if (back.w > 0) addHit(Hit::Kind::Back, back);
    const Rect info{vp.right() - safe.right - 52.f, vp.y + safe.top + 6.f, 44.f, 44.f};
    widgets::infoButton(r, info);
    addHit(Hit::Kind::Info, info);
    if (drag_) {
        const bool canPull = app_.outerHome(drag_->task, id_).has_value();
        dragBar_ = widgets::dragBar(r, {vp.x, vp.y, vp.w, top - vp.y}, safe, drag_->zone, canPull,
                                    canPull ? app_.pullOutLabel(drag_->task, id_) : std::string());
    } else {
        addHit(Hit::Kind::Fab, widgets::fab(r, vp, safe), {}, selected_);
    }
}

// ---- interaction ---------------------------------------------------------------------------

bool CalendarScreen::cancelDrag() {
    if (!drag_) return false;
    drag_.reset();
    return true;
}

void CalendarScreen::updateDrag() {
    if (!drag_) return;
    drag_->zone = dragBar_.at(drag_->finger);
    drag_->targetDay = 0;
    for (const DayCell& c : cells_) {
        if (c.rect.contains(drag_->finger)) drag_->targetDay = c.day;
    }
}

void CalendarScreen::onGesture(const Gesture& g) {
    core::Document& doc = app_.doc();
    switch (g.type) {
        case Gesture::Type::Tap: {
            auto hit = hitTest(g.pos);
            if (!hit) return;
            switch (hit->kind) {
                case Hit::Kind::Back: app_.back(); break;
                case Hit::Kind::Info: app_.openDetails(id_); break;
                case Hit::Kind::PrevMonth: shiftMonth(-1); break;
                case Hit::Kind::NextMonth: shiftMonth(1); break;
                case Hit::Kind::Today: {
                    const core::LocalDate t = core::localDate(doc.now());
                    shiftMonth((t.year - year_) * 12 + (t.month - month_));
                    selected_ = core::startOfLocalDay(doc.now());
                    break;
                }
                case Hit::Kind::Day:
                    selected_ = hit->day;
                    agenda_.offset = 0.f;
                    break;
                case Hit::Kind::Event: app_.navigateTo(hit->id); break;
                case Hit::Kind::EventDone:
                    if (const Object* t = doc.find(hit->id)) (void)doc.setDone(hit->id, !t->done);
                    break;
                case Hit::Kind::Fab:
                case Hit::Kind::AddEvent: app_.createEvent(id_, selected_); break;
            }
            break;
        }
        case Gesture::Type::LongPress: {
            auto hit = hitTest(g.pos);
            if (!hit || (hit->kind != Hit::Kind::Event && hit->kind != Hit::Kind::EventDone)) return;
            Drag d;
            d.task = hit->id;
            d.finger = g.pos;
            d.size = {std::max(96.f, grid_.w / 7.f), kChipH + 6.f};
            d.grab = {d.size.x / 2, d.size.y / 2};
            drag_ = d;
            agenda_.stop();
            updateDrag();
            break;
        }
        case Gesture::Type::Drag:
            if (drag_) {
                drag_->finger = g.pos;
                updateDrag();
            }
            break;
        case Gesture::Type::DragEnd:
            if (drag_) {
                drag_->finger = g.pos;
                updateDrag();
                const Drag d = *drag_;
                drag_.reset();
                if (d.zone == widgets::DropZone::Trash) {
                    app_.removeObject(d.task);
                } else if (d.zone == widgets::DropZone::PullOut) {
                    app_.pullOut(d.task, id_);
                } else if (d.targetDay != 0) {
                    const Object* t = doc.find(d.task);
                    if (t && t->schedule) {
                        const core::TimeMs tod = t->schedule->startMs - core::startOfLocalDay(t->schedule->startMs);
                        const core::TimeMs dur = t->schedule->endMs - t->schedule->startMs;
                        const core::TimeMs start = d.targetDay + tod;
                        if (start != t->schedule->startMs) {
                            (void)doc.setSchedule(d.task, core::Schedule{start, start + dur, t->schedule->allDay});
                            selected_ = d.targetDay;
                        }
                    }
                }
            }
            break;
        case Gesture::Type::Pan:
            if (drag_) break;
            if (!panning_) {
                panning_ = true;
                swipeDx_ = 0.f;
                panInGrid_ = grid_.contains(g.pos - g.delta);
            }
            if (panInGrid_) swipeDx_ += g.delta.x;
            else agenda_.pan(g.delta.y);
            break;
        case Gesture::Type::PanEnd:
            if (panning_ && panInGrid_ && std::fabs(swipeDx_) > 50.f) shiftMonth(swipeDx_ < 0 ? 1 : -1);
            else if (panning_ && !panInGrid_) agenda_.fling(g.velocity.y);
            panning_ = false;
            break;
        case Gesture::Type::Cancel:
            drag_.reset();
            panning_ = false;
            break;
        default: break;
    }
}

void CalendarScreen::onScroll(const ui::ScrollEvent& e) {
    if (grid_.contains(e.pos)) shiftMonth(e.dy > 0 ? -1 : 1);
    else agenda_.pan(e.dy);
}

void CalendarScreen::update(float dt) { agenda_.update(dt); }

}  // namespace drugie::app
