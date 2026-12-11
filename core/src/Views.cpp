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
        if (k->kind != ObjectKind::Agenda && k->kind != ObjectKind::Timetable) out.push_back(k->id);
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
        if (o->kind == ObjectKind::Timetable) continue;  // its times are within its cycle, not dates
        // A done task's content counts as done here (its own state unchanged):
        // only an agenda inside that task still shows it.
        if (!(o->kind == ObjectKind::Task && o->done))
            for (const ObjectId& k : o->children) stack.push_back(k);
        if (!o->schedule) continue;
        if (o->kind == ObjectKind::Task) {
            if (o->done && o->schedule->startMs < now) continue;  // done and its time has passed
            if (o->anchorMs > now) continue;                       // not shown yet (its display start)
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

bool countsAsDone(const Document& doc, const Object& o) {
    if (o.kind != ObjectKind::TaskList) return o.done;
    const auto kids = doc.children(o.id);
    return !kids.empty() && std::all_of(kids.begin(), kids.end(), [](const Object* k) { return k->done; });
}

TimeMs doneTime(const Document& doc, const Object& o) {
    if (o.kind != ObjectKind::TaskList) return o.doneMs ? o.doneMs : o.updatedMs;
    TimeMs t = 0;
    for (const Object* k : doc.children(o.id)) t = std::max(t, k->doneMs ? k->doneMs : k->updatedMs);
    return t;
}

std::vector<const Object*> undoneTasksInside(const Document& doc, const ObjectId& id) {
    std::vector<const Object*> out;
    const Object* root = doc.find(id);
    if (!root) return out;
    std::vector<ObjectId> stack(root->children.rbegin(), root->children.rend());
    while (!stack.empty()) {
        const Object* o = doc.find(stack.back());
        stack.pop_back();
        if (!o || o->done || o->kind == ObjectKind::Timetable) continue;
        if (o->kind == ObjectKind::Task) out.push_back(o);
        for (auto it = o->children.rbegin(); it != o->children.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

std::vector<const Object*> deadlines(const Document& doc, TimeMs now) {
    std::vector<const Object*> out;
    std::vector<ObjectId> stack{kRootId};
    while (!stack.empty()) {
        const Object* o = doc.find(stack.back());
        stack.pop_back();
        if (!o || o->kind == ObjectKind::Timetable) continue;  // a cycle's times, not dates
        if (o->schedule && o->kind == ObjectKind::Task && !(o->done && o->schedule->startMs < now) &&
            o->anchorMs <= now)  // shown from its display start on
            out.push_back(o);
        if (o->schedule && o->kind == ObjectKind::Event && std::max(o->schedule->endMs, o->schedule->startMs) >= now)
            out.push_back(o);
        if (o->done) continue;
        for (const ObjectId& k : o->children) stack.push_back(k);
    }
    std::sort(out.begin(), out.end(), before);
    return out;
}

int cycleDaysOf(const Object& timetable) { return timetable.cycleDays > 0 ? timetable.cycleDays : 7; }

TimeMs timetableStart(const Object& timetable) {
    return startOfLocalDay(timetable.anchorMs ? timetable.anchorMs : timetable.createdMs);
}

TimeMs timetableTime(TimeMs cycleStart, TimeMs relative) {
    const LocalDate d = localDate(cycleStart);
    const TimeMs day = relative / kDayMs, minutes = (relative % kDayMs) / kMinuteMs;
    return localTime(d.year, d.month, d.day + static_cast<int>(day), 0, static_cast<int>(minutes));
}

bool isTimetableActive(const Document& doc, const ObjectId& timetable) {
    const Object* t = doc.timeline();
    return t && std::find(t->selection.begin(), t->selection.end(), timetable) != t->selection.end();
}

std::vector<Occurrence> timetableOccurrences(const Document& doc, TimeMs from, TimeMs to) {
    std::vector<Occurrence> out;
    const Object* timeline = doc.timeline();
    if (!timeline || to <= from) return out;
    for (const ObjectId& id : timeline->selection) {
        const Object* tt = doc.find(id);
        if (!tt || tt->kind != ObjectKind::Timetable || tt->parent != timeline->id) continue;
        const int n = cycleDaysOf(*tt);
        const TimeMs start = timetableStart(*tt);
        const LocalDate sd = localDate(start);
        const auto items = doc.children(tt->id);
        // From the first cycle that can still reach `from` (a day early, for DST and long events).
        const TimeMs cycleMs = static_cast<TimeMs>(n) * kDayMs;
        long long k = from > start ? (from - start) / cycleMs - 1 : 0;
        if (k < 0) k = 0;
        for (int guard = 0; guard < 10000; ++guard, ++k) {
            const TimeMs base = localTime(sd.year, sd.month, sd.day + static_cast<int>(k * n));
            if (base >= to) break;
            for (const Object* item : items) {
                if (!item->schedule) continue;
                const TimeMs s = timetableTime(base, item->schedule->startMs);
                const TimeMs e = s + std::max<TimeMs>(0, item->schedule->endMs - item->schedule->startMs);
                if (s >= to || std::max(e, s + 1) <= from) continue;
                if (std::any_of(tt->pauses.begin(), tt->pauses.end(),
                                [s](const auto& p) { return s >= p.first && s < p.second; }))
                    continue;  // called off
                const bool done = item->kind == ObjectKind::Task &&
                                  std::find(item->doneOccurrences.begin(), item->doneOccurrences.end(), s) !=
                                      item->doneOccurrences.end();
                out.push_back({item, tt, s, e, done});
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const Occurrence& a, const Occurrence& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.item->id < b.item->id;
    });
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
    const bool done = countsAsDone(doc, o);
    const TimeMs doneAt = doneTime(doc, o);  // before 0.6 the time was not kept: when last changed
    const TimeMs ref = done ? doneAt : now;
    // Moves with the present from `from`; before that it waits at `waitAt`.
    const auto follow = [&](TimeMs from, TimeMs waitAt) {
        if (ref < from) {
            p.mode = done ? Mode::Stopped : Mode::Waiting;
            p.at = waitAt;
        } else {
            p.mode = done ? Mode::Stopped : Mode::Following;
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
                p.mode = done ? Mode::Stopped : Mode::Following;
                p.at = ref;
                p.overdue = true;
            }
            return p;
        }
        // A deadline day: on the axis at that day's end until then; overdue after it.
        const LocalDate d = localDate(o.schedule->startMs);
        const TimeMs due = timelineNextDay(localTime(d.year, d.month, d.day, hour), hour);
        if (ref < due) {
            p.mode = Mode::OnAxis;
            p.at = due - kMinuteMs;
        } else {
            p.mode = done ? Mode::Stopped : Mode::Following;
            p.at = ref;
            p.overdue = true;
        }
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
            if (k->kind != ObjectKind::Event && k->kind != ObjectKind::Timetable) add(*k);
    // Dated tasks anywhere, but not inside anything done.
    std::vector<ObjectId> stack{kRootId};
    while (!stack.empty()) {
        const Object* o = doc.find(stack.back());
        stack.pop_back();
        if (!o || o->kind == ObjectKind::Timetable) continue;  // repeated by timetableOccurrences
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
