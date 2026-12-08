#include "drugie/core/Views.hpp"

#include <algorithm>
#include <unordered_set>

#include "drugie/core/Time.hpp"

namespace drugie::core {

namespace {
bool before(const Object* a, const Object* b) {
    if (a->schedule->startMs != b->schedule->startMs) return a->schedule->startMs < b->schedule->startMs;
    if (a->title != b->title) return a->title < b->title;
    return a->id < b->id;
}
}  // namespace

TimeMs nextMidnight(TimeMs dayStart) {
    const LocalDate d = localDate(dayStart);
    return localTime(d.year, d.month, d.day + 1);
}

std::vector<ObjectId> calendarsAbove(const Document& doc, const ObjectId& calendar) {
    std::vector<ObjectId> out;
    const Object* c = doc.find(calendar);
    if (!c || c->kind != ObjectKind::Calendar) return out;
    std::vector<ObjectId> path = doc.pathTo(c->parent);
    if (!path.empty()) path.pop_back();  // its own canvas holds its neighbours, not calendars above
    for (const ObjectId& a : path)
        for (const Object* k : doc.children(a))
            if (k->kind == ObjectKind::Calendar) out.push_back(k->id);
    return out;
}

std::vector<ObjectId> calendarsBelow(const Document& doc, const ObjectId& calendar) {
    std::vector<ObjectId> out;
    const Object* c = doc.find(calendar);
    if (!c || c->kind != ObjectKind::Calendar) return out;
    // Everything under its canvas deeper than its neighbours.
    std::vector<std::pair<ObjectId, int>> stack;
    for (const Object* k : doc.children(c->parent)) stack.push_back({k->id, 0});
    std::reverse(stack.begin(), stack.end());
    while (!stack.empty()) {
        auto [id, depth] = stack.back();
        stack.pop_back();
        const Object* o = doc.find(id);
        if (!o) continue;
        if (depth > 0 && o->kind == ObjectKind::Calendar) out.push_back(id);
        const auto kids = doc.children(id);
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back({(*it)->id, depth + 1});
    }
    return out;
}

std::vector<const Object*> calendarTasks(const Document& doc, const ObjectId& calendar) {
    std::vector<const Object*> out;
    const Object* c = doc.find(calendar);
    if (!c || c->kind != ObjectKind::Calendar) return out;
    std::unordered_set<ObjectId> seen;
    auto add = [&](const ObjectId& cal) {
        for (const Object* t : doc.children(cal))
            if (t->schedule && seen.insert(t->id).second) out.push_back(t);
    };
    add(calendar);
    for (const ObjectId& a : calendarsAbove(doc, calendar)) add(a);
    const auto below = calendarsBelow(doc, calendar);
    for (const ObjectId& s : c->selection)
        if (std::find(below.begin(), below.end(), s) != below.end()) add(s);
    return out;
}

std::vector<ObjectId> agendaCandidates(const Document& doc, const ObjectId& agenda) {
    std::vector<ObjectId> out;
    const Object* a = doc.find(agenda);
    if (!a || a->kind != ObjectKind::Agenda) return out;
    for (const Object* k : doc.children(a->parent))
        if (k->kind != ObjectKind::Agenda) out.push_back(k->id);
    return out;
}

bool agendaUses(const Object& agenda, const ObjectId& candidate) {
    return std::find(agenda.selection.begin(), agenda.selection.end(), candidate) == agenda.selection.end();
}

std::vector<const Object*> agendaItems(const Document& doc, const ObjectId& agenda, TimeMs now) {
    std::vector<const Object*> out;
    const Object* a = doc.find(agenda);
    if (!a) return out;
    std::unordered_set<ObjectId> seen;
    std::vector<ObjectId> stack;
    for (const ObjectId& s : agendaCandidates(doc, agenda))
        if (agendaUses(*a, s)) stack.push_back(s);
    while (!stack.empty()) {
        const ObjectId id = stack.back();
        stack.pop_back();
        const Object* o = doc.find(id);
        if (!o || !seen.insert(id).second) continue;
        // A done task's content counts as done here (its own state unchanged):
        // only an agenda inside that task still shows it.
        if (!(o->kind == ObjectKind::Task && o->done))
            for (const ObjectId& k : o->children) stack.push_back(k);
        if (!o->schedule) continue;
        if (o->kind == ObjectKind::Task) {
            if (o->done && o->schedule->startMs < now) continue;  // done and its time has passed
        } else if (o->kind == ObjectKind::Event) {
            if (std::max(o->schedule->endMs, o->schedule->startMs) < now) continue;
        } else {
            continue;  // a day's own date
        }
        out.push_back(o);
    }
    std::sort(out.begin(), out.end(), before);
    return out;
}

std::vector<const Object*> deadlines(const Document& doc, TimeMs now) {
    std::vector<const Object*> out;
    std::vector<ObjectId> stack{kRootId};
    while (!stack.empty()) {
        const Object* o = doc.find(stack.back());
        stack.pop_back();
        if (!o) continue;
        if (o->schedule && o->kind == ObjectKind::Task && !(o->done && o->schedule->startMs < now)) out.push_back(o);
        if (o->schedule && o->kind == ObjectKind::Event && std::max(o->schedule->endMs, o->schedule->startMs) >= now)
            out.push_back(o);
        if (o->done) continue;
        for (const ObjectId& k : o->children) stack.push_back(k);
    }
    std::sort(out.begin(), out.end(), before);
    return out;
}

TimeMs timelineDayStart(TimeMs t, int hour) {
    const LocalDate d = localDate(t);
    const TimeMs start = localTime(d.year, d.month, d.day, hour);
    return start <= t ? start : localTime(d.year, d.month, d.day - 1, hour);
}

TimeMs timelineNextDay(TimeMs dayStart, int hour) {
    const LocalDate d = localDate(dayStart);
    return localTime(d.year, d.month, d.day + 1, hour);
}

int dayStartHourOf(const Document& doc) {
    const Object* t = doc.timeline();
    return t ? t->dayStartHour : kDefaultDayStartHour;
}

TimelinePlace timelinePlace(const Document& doc, const Object& o, TimeMs now) {
    using Mode = TimelinePlace::Mode;
    const int hour = dayStartHourOf(doc);
    TimelinePlace p{&o, Mode::Following, now, false};
    const TimeMs doneAt = o.doneMs ? o.doneMs : o.updatedMs;  // before 0.6 the time was not kept
    const TimeMs ref = o.done ? doneAt : now;
    // Moves with the present from `from`; before that it waits at `waitAt`.
    const auto follow = [&](TimeMs from, TimeMs waitAt) {
        if (ref < from) {
            p.mode = o.done ? Mode::Stopped : Mode::Waiting;
            p.at = waitAt;
        } else {
            p.mode = o.done ? Mode::Stopped : Mode::Following;
            p.at = ref;
        }
    };
    if (o.kind == ObjectKind::Task && o.schedule) {
        if (!o.schedule->allDay) {
            const TimeMs due = o.schedule->startMs;
            if (ref <= due) {
                p.mode = Mode::OnAxis;
                p.at = due;
            } else {
                p.mode = o.done ? Mode::Stopped : Mode::Following;
                p.at = ref;
                p.overdue = true;
            }
            return p;
        }
        const LocalDate d = localDate(o.schedule->startMs);
        const TimeMs start = localTime(d.year, d.month, d.day, hour);
        follow(start, start);
        p.overdue = ref >= timelineNextDay(start, hour);
        return p;
    }
    const TimeMs anchor = o.anchorMs ? o.anchorMs : o.createdMs;
    follow(timelineDayStart(anchor, hour), anchor);
    return p;
}

std::vector<TimelinePlace> timelinePlaces(const Document& doc, TimeMs now) {
    std::vector<TimelinePlace> out;
    std::unordered_set<ObjectId> seen;
    const auto add = [&](const Object& o) {
        if (seen.insert(o.id).second) out.push_back(timelinePlace(doc, o, now));
    };
    if (const Object* t = doc.timeline())
        for (const Object* k : doc.children(t->id))
            if (k->kind != ObjectKind::Event) add(*k);
    // Dated tasks anywhere, but not inside anything done.
    std::vector<ObjectId> stack{kRootId};
    while (!stack.empty()) {
        const Object* o = doc.find(stack.back());
        stack.pop_back();
        if (!o) continue;
        if (o->kind == ObjectKind::Task && o->schedule) add(*o);
        if (o->done) continue;
        for (const ObjectId& k : o->children) stack.push_back(k);
    }
    std::stable_sort(out.begin(), out.end(), [](const TimelinePlace& a, const TimelinePlace& b) {
        if (a.at != b.at) return a.at < b.at;
        if (a.object->title != b.object->title) return a.object->title < b.object->title;
        return a.object->id < b.object->id;
    });
    return out;
}

}  // namespace drugie::core
