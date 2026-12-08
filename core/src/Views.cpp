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

const Object* dayOf(const Document& doc, TimeMs dayStart) {
    const Object* w = doc.week();
    if (!w) return nullptr;
    for (const Object* d : doc.children(w->id))
        if (d->schedule && d->schedule->startMs == dayStart) return d;
    return nullptr;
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

std::vector<const Object*> tasksOnDay(const Document& doc, TimeMs dayStart) {
    std::vector<const Object*> out;
    const TimeMs end = nextMidnight(dayStart);
    for (const Object* o : doc.liveObjects()) {
        if (o->kind == ObjectKind::Task && o->schedule && o->schedule->startMs >= dayStart && o->schedule->startMs < end)
            out.push_back(o);
    }
    std::sort(out.begin(), out.end(), before);
    return out;
}

}  // namespace drugie::core
