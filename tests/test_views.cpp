#include <algorithm>

#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/core/Serialization.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"

using namespace drugie::core;

namespace {
[[maybe_unused]] bool has(const std::vector<ObjectId>& v, const ObjectId& id) {
    return std::find(v.begin(), v.end(), id) != v.end();
}
bool has(const std::vector<const Object*>& v, const ObjectId& id) {
    return std::any_of(v.begin(), v.end(), [&](const Object* o) { return o->id == id; });
}
// A clock fixed at noon of a weekday.
const TimeMs kNow = localTime(2026, 12, 9, 12);
Document::Clock fixedClock() {
    return [] { return kNow; };
}
ObjectId dated(Document& doc, const ObjectId& cal, const char* title, TimeMs start) {
    auto t = doc.create(cal, ObjectKind::Task, title).value();
    (void)doc.setSchedule(t, Schedule{start, start + kHourMs, false});
    return t;
}
}  // namespace

TEST(calendars_show_those_above_and_chosen_below) {
    Document doc("d", fixedClock());
    auto a = doc.create(kRootId, ObjectKind::Calendar, "A").value();
    auto a2 = doc.create(kRootId, ObjectKind::Calendar, "A2").value();  // beside A: neither above nor below
    auto t = doc.create(kRootId, ObjectKind::Task, "T").value();
    auto b = doc.create(t, ObjectKind::Calendar, "B").value();
    auto u = doc.create(t, ObjectKind::Task, "U").value();
    auto c = doc.create(u, ObjectKind::Calendar, "C").value();
    auto ta = dated(doc, a, "ta", kNow);
    auto tb = dated(doc, b, "tb", kNow);
    auto tc = dated(doc, c, "tc", kNow);

    CHECK((calendarsAbove(doc, b) == std::vector<ObjectId>{a, a2}));
    CHECK(calendarsAbove(doc, a).empty());
    CHECK((calendarsBelow(doc, a) == std::vector<ObjectId>{b, c}));
    CHECK((calendarsBelow(doc, b) == std::vector<ObjectId>{c}));

    CHECK(has(calendarTasks(doc, b), ta));   // from above: always
    CHECK(!has(calendarTasks(doc, b), tc));  // from below: only when chosen
    CHECK(!has(calendarTasks(doc, a), tb));
    CHECK(doc.setSelection(a, {b}).ok());
    CHECK(has(calendarTasks(doc, a), tb));
    CHECK(!has(calendarTasks(doc, a), tc));
    CHECK(calendarTasks(doc, a).front()->id == ta);  // its own first
}

TEST(agenda_lists_dated_items_of_its_neighbours_chronologically) {
    Document doc("d", fixedClock());
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    (void)doc.create(list, ObjectKind::Task, "undated");
    auto agenda = doc.create(kRootId, ObjectKind::Agenda, "Terminy").value();
    auto tomorrow = dated(doc, cal, "jutro", kNow + kDayMs);
    auto late = dated(doc, cal, "zaległe", kNow - 2 * kHourMs);
    auto doneLate = dated(doc, cal, "zrobione", kNow - kHourMs);
    (void)doc.setDone(doneLate, true);
    auto doneSoon = dated(doc, cal, "zrobione wkrótce", kNow + kHourMs);
    (void)doc.setDone(doneSoon, true);

    auto items = agendaItems(doc, agenda, kNow);
    REQUIRE(items.size() == 3);
    CHECK(items[0]->id == late);  // overdue and not done: still there, first
    CHECK(items[1]->id == doneSoon);  // done, but its time has not passed yet
    CHECK(items[2]->id == tomorrow);
    CHECK(!has(items, doneLate));

    // Every neighbour is a source unless left out; new ones count at once.
    CHECK((agendaCandidates(doc, agenda) == std::vector<ObjectId>{cal, list}));
    CHECK(doc.setSelection(agenda, {cal}).ok());
    CHECK(agendaItems(doc, agenda, kNow).empty());
    auto cal2 = doc.create(kRootId, ObjectKind::Calendar, "K2").value();
    auto later = dated(doc, cal2, "nowe", kNow + 3 * kDayMs);
    CHECK(has(agendaItems(doc, agenda, kNow), later));
}

TEST(agenda_ignores_the_content_of_done_tasks) {
    Document doc("d", fixedClock());
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto agenda = doc.create(kRootId, ObjectKind::Agenda, "Terminy").value();
    auto big = dated(doc, cal, "duże", kNow + kDayMs);
    auto inner = doc.create(big, ObjectKind::Calendar, "w środku").value();
    auto sub = dated(doc, inner, "podzadanie", kNow + 2 * kDayMs);
    CHECK(has(agendaItems(doc, agenda, kNow), sub));
    CHECK(doc.setDone(big, true).ok());
    CHECK(!has(agendaItems(doc, agenda, kNow), sub));
    CHECK(has(agendaItems(doc, agenda, kNow), big));  // its own time has not passed
    CHECK(!doc.find(sub)->done);                      // its state is unchanged
    // An agenda inside the done task still sees it.
    auto own = doc.create(big, ObjectKind::Agenda, "Tu").value();
    CHECK(has(agendaItems(doc, own, kNow), sub));
}

TEST(timeline_comes_into_being_on_its_own) {
    Document doc("d", fixedClock());
    CHECK(!doc.timeline());
    CHECK(!doc.create(kRootId, ObjectKind::Timeline, "T").ok());
    auto tl = doc.ensureTimeline().value();
    CHECK(doc.ensureTimeline().value() == tl);
    CHECK(doc.timeline()->id == tl);
    CHECK(!doc.move(tl, doc.create(kRootId, ObjectKind::Task, "T").value(), 0).ok());
    // Tasks, notes and events go on it; an event at the next full hour unless set.
    auto e = doc.create(tl, ObjectKind::Event, "Spotkanie").value();
    CHECK(doc.find(e)->schedule->startMs == startOfLocalDay(kNow) + 13 * kHourMs);
    CHECK(!doc.create(kRootId, ObjectKind::Event, "x").ok());  // only on the timeline
    CHECK(doc.create(tl, ObjectKind::Task, "Zadanie").ok());
    auto n = doc.create(tl, ObjectKind::Note, "Notatka").value();
    CHECK(doc.create(tl, ObjectKind::TaskList, "Lista").ok());  // everything a task's canvas holds
    CHECK(!doc.create(tl, ObjectKind::MindNode, "x").ok());
    // A note is ticked off like a task, and when is kept.
    CHECK(doc.setDone(n, true).ok());
    CHECK(doc.find(n)->doneMs == kNow);
    CHECK(doc.setDone(n, false).ok());
    CHECK(doc.find(n)->doneMs == 0);
    CHECK(kindFromString("week") == ObjectKind::Timeline);  // 0.5 files
    CHECK(doc.validate().empty());
}

TEST(timeline_days_change_at_the_set_hour) {
    Document doc("d", fixedClock());
    const TimeMs today = startOfLocalDay(kNow);
    CHECK(dayStartHourOf(doc) == 4);
    CHECK(timelineDayStart(kNow, 4) == today + 4 * kHourMs);
    CHECK(timelineDayStart(today + 3 * kHourMs, 4) == today - kDayMs + 4 * kHourMs);  // 3:00 is still yesterday
    CHECK(timelineNextDay(today + 4 * kHourMs, 4) == today + kDayMs + 4 * kHourMs);
    auto tl = doc.ensureTimeline().value();
    CHECK(doc.setDayStartHour(tl, 6).ok());
    CHECK(dayStartHourOf(doc) == 6);
    CHECK(doc.setDayStartHour(tl, 24).ok());
    CHECK(doc.find(tl)->dayStartHour == 0);
}

TEST(timeline_items_without_a_deadline_move_with_the_present) {
    TimeMs now = kNow;
    Document doc("d", [&] { return now; });
    using Mode = TimelinePlace::Mode;
    auto tl = doc.ensureTimeline().value();
    auto task = doc.create(tl, ObjectKind::Task, "Teraz").value();
    const TimeMs tomorrow3pm = startOfLocalDay(kNow) + kDayMs + 15 * kHourMs;
    auto later = doc.create(tl, ObjectKind::Note, "Jutro").value();
    CHECK(doc.setAnchor(later, tomorrow3pm).ok());
    auto p = timelinePlace(doc, *doc.find(task), now);
    CHECK(p.mode == Mode::Following);
    CHECK(p.at == now);
    p = timelinePlace(doc, *doc.find(later), now);
    CHECK(p.mode == Mode::Waiting);
    CHECK(p.at == tomorrow3pm);
    // Its day has come (after 4:00): it moves with the present, before its hour too.
    now = startOfLocalDay(kNow) + kDayMs + 5 * kHourMs;
    p = timelinePlace(doc, *doc.find(later), now);
    CHECK(p.mode == Mode::Following);
    CHECK(p.at == now);
    // Ticked off: it stays where the present was.
    CHECK(doc.setDone(task, true).ok());
    const TimeMs doneAt = now;
    now += 3 * kHourMs;
    p = timelinePlace(doc, *doc.find(task), now);
    CHECK(p.mode == Mode::Stopped);
    CHECK(p.at == doneAt);
    // Everything on the timeline, by time (the root only holds it).
    const auto all = timelinePlaces(doc, now);
    REQUIRE(all.size() == 2);
    CHECK(all[0].object->id == task);
    CHECK(all[1].object->id == later);
}

TEST(timeline_dated_tasks_leave_the_axis_when_overdue) {
    TimeMs now = kNow;  // 12:00
    Document doc("d", [&] { return now; });
    using Mode = TimelinePlace::Mode;
    const TimeMs today = startOfLocalDay(kNow);
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto late = dated(doc, cal, "Raport", today + 15 * kHourMs);
    auto early = dated(doc, cal, "Telefon", today + 14 * kHourMs);
    auto p = timelinePlace(doc, *doc.find(late), now);
    CHECK(p.mode == Mode::OnAxis);
    CHECK(p.at == today + 15 * kHourMs);
    CHECK(!p.overdue);
    now = today + 14 * kHourMs - kMinuteMs;
    CHECK(doc.setDone(early, true).ok());  // done in time: stays on the axis
    now = today + 16 * kHourMs;
    CHECK(timelinePlace(doc, *doc.find(early), now).mode == Mode::OnAxis);
    p = timelinePlace(doc, *doc.find(late), now);
    CHECK(p.mode == Mode::Following);
    CHECK(p.at == now);
    CHECK(p.overdue);
    CHECK(doc.setDone(late, true).ok());  // ticked off late: stops there
    now = today + 18 * kHourMs;
    p = timelinePlace(doc, *doc.find(late), now);
    CHECK(p.mode == Mode::Stopped);
    CHECK(p.at == today + 16 * kHourMs);
    CHECK(p.overdue);
    // A deadline day without an hour: on the axis at that day's end, then overdue with the present.
    auto day = doc.create(cal, ObjectKind::Task, "Kiedyś jutro").value();
    CHECK(doc.setSchedule(day, Schedule{today + kDayMs, today + kDayMs, true}).ok());
    p = timelinePlace(doc, *doc.find(day), now);
    CHECK(p.mode == Mode::OnAxis);
    CHECK(p.at == today + 2 * kDayMs + 4 * kHourMs - kMinuteMs);
    now = today + 2 * kDayMs + 5 * kHourMs;  // the day after: overdue
    p = timelinePlace(doc, *doc.find(day), now);
    CHECK(p.mode == Mode::Following);
    CHECK(p.overdue);
    // Inside a done task its dated tasks are left out.
    auto big = doc.create(kRootId, ObjectKind::Task, "Duże").value();
    auto inner = doc.create(big, ObjectKind::Calendar, "W środku").value();
    auto hidden = dated(doc, inner, "Ukryte", today + 20 * kHourMs);
    const auto has = [&](const ObjectId& id) {
        const auto all = timelinePlaces(doc, now);
        return std::any_of(all.begin(), all.end(), [&](const TimelinePlace& x) { return x.object->id == id; });
    };
    CHECK(has(hidden));
    CHECK(doc.setDone(big, true).ok());
    CHECK(!has(hidden));
}

TEST(deadlines_list_everything_dated_chronologically) {
    TimeMs now = kNow;
    Document doc("d", [&] { return now; });
    const TimeMs today = startOfLocalDay(kNow);
    auto tl = doc.ensureTimeline().value();
    auto t = doc.create(tl, ObjectKind::Task, "Projekt").value();
    auto cal = doc.create(t, ObjectKind::Calendar, "K").value();
    auto late = dated(doc, cal, "Zaległe", today + 9 * kHourMs);
    auto later = dated(doc, cal, "Później", today + 15 * kHourMs);
    auto old = dated(doc, cal, "Zrobione", today + 8 * kHourMs);
    CHECK(doc.setDone(old, true).ok());
    auto ev = doc.create(tl, ObjectKind::Event, "Spotkanie").value();
    CHECK(doc.setSchedule(ev, Schedule{today + 14 * kHourMs, today + 15 * kHourMs, false}).ok());
    auto past = doc.create(tl, ObjectKind::Event, "Było").value();
    CHECK(doc.setSchedule(past, Schedule{today + 7 * kHourMs, today + 8 * kHourMs, false}).ok());
    auto d = deadlines(doc, now);
    REQUIRE(d.size() == 3);
    CHECK(d[0]->id == late);  // overdue, not done: still there
    CHECK(d[1]->id == ev);
    CHECK(d[2]->id == later);
    CHECK(doc.setDone(t, true).ok());  // inside something done: gone
    CHECK(deadlines(doc, now).size() == 1);
}

TEST(a_list_is_done_when_all_its_tasks_are_and_done_tasks_go_down) {
    Document doc("d", fixedClock());
    auto tl = doc.ensureTimeline().value();
    auto list = doc.create(tl, ObjectKind::TaskList, "Zakupy").value();
    CHECK(!doc.setDone(list, true).ok());  // never ticked off itself
    auto a = doc.create(list, ObjectKind::Task, "A").value();
    auto b = doc.create(list, ObjectKind::Task, "B").value();
    auto c = doc.create(list, ObjectKind::Task, "C").value();
    CHECK(!countsAsDone(doc, *doc.find(list)));
    CHECK(doc.setDone(a, true).ok());  // right under the undone ones
    CHECK((doc.find(list)->children == std::vector<ObjectId>{b, c, a}));
    CHECK(doc.setDone(c, true).ok());
    CHECK((doc.find(list)->children == std::vector<ObjectId>{b, c, a}));
    CHECK(doc.setDone(a, false).ok());  // back to the end of the undone ones
    CHECK((doc.find(list)->children == std::vector<ObjectId>{b, a, c}));
    CHECK(doc.setDone(a, true).ok());
    CHECK(doc.setDone(b, true).ok());
    CHECK(countsAsDone(doc, *doc.find(list)));
    CHECK(timelinePlace(doc, *doc.find(list), kNow + kHourMs).mode == TimelinePlace::Mode::Stopped);
}

TEST(timetables_repeat_on_the_timeline_from_their_start) {
    Document doc("d", fixedClock());
    auto tl = doc.ensureTimeline().value();
    auto tt = doc.create(tl, ObjectKind::Timetable, "Szkoła").value();
    const TimeMs monday = localTime(2026, 12, 7);  // the week of kNow
    CHECK(doc.setAnchor(tt, monday).ok());
    auto lesson = doc.create(tt, ObjectKind::Event, "Matematyka").value();
    CHECK(doc.setSchedule(lesson, Schedule{10 * kHourMs, 11 * kHourMs, false}).ok());  // Monday 10:00
    auto homework = doc.create(tt, ObjectKind::Task, "Zadanie domowe").value();
    CHECK(doc.setSchedule(homework, Schedule{2 * kDayMs + 18 * kHourMs, 2 * kDayMs + 18 * kHourMs, false}).ok());
    CHECK(!doc.setSchedule(homework, Schedule{7 * kDayMs, 7 * kDayMs, false}).ok());  // outside the week
    const TimeMs to = monday + 14 * kDayMs;
    CHECK(timetableOccurrences(doc, monday, to).empty());  // not active yet
    CHECK(doc.setSelection(tl, {tt}).ok());
    auto occ = timetableOccurrences(doc, monday, to);
    REQUIRE(occ.size() == 4);
    CHECK(occ[0].item->id == lesson);
    CHECK(occ[0].start == localTime(2026, 12, 7, 10));
    CHECK(occ[1].start == localTime(2026, 12, 9, 18));
    CHECK(occ[2].start == localTime(2026, 12, 14, 10));
    CHECK(timetableOccurrences(doc, monday - 7 * kDayMs, monday).empty());  // nothing before its start
    // Each occurrence of a task is ticked off on its own.
    CHECK(doc.setOccurrenceDone(homework, occ[1].start, true).ok());
    occ = timetableOccurrences(doc, monday, to);
    CHECK(occ[1].done);
    CHECK(!occ[3].done);
    // Called off for the second week.
    CHECK(doc.setPauses(tt, {{monday + 7 * kDayMs, monday + 14 * kDayMs}}).ok());
    CHECK(timetableOccurrences(doc, monday, to).size() == 2);
    // A 3-day cycle.
    CHECK(doc.setPauses(tt, {{monday + 9 * kDayMs, monday + 10 * kDayMs}, {monday + 1 * kDayMs, monday + 3 * kDayMs}}).ok());
    CHECK(timetableOccurrences(doc, monday, to).size() == 2);  // both Wednesdays called off
    CHECK(doc.find(tt)->pauses.front().first == monday + kDayMs);  // sorted
    CHECK(doc.setPauses(tt, {}).ok());
    CHECK(doc.setCycleDays(tt, 3).ok());
    CHECK(timetableOccurrences(doc, monday, monday + 6 * kDayMs).size() == 4);
    // Its times are not dates: nothing of it in the deadlines or on the timeline as such.
    CHECK(deadlines(doc, kNow).empty());
    for (const TimelinePlace& p : timelinePlaces(doc, kNow)) CHECK(p.object->parent != tt);
    // Saved and loaded.
    auto back = deserializeDocument(serializeDocument(doc), "d", fixedClock());
    REQUIRE(back.ok());
    CHECK(back.value().find(tt)->cycleDays == 3);
    CHECK(back.value().find(homework)->doneOccurrences.size() == 1);
    CHECK(back.value().validate().empty());
}

TEST(dated_tasks_show_in_deadlines_from_their_display_start) {
    Document doc("d", fixedClock());
    auto tl = doc.ensureTimeline().value();
    auto t = doc.create(tl, ObjectKind::Task, "Projekt").value();
    auto cal = doc.create(t, ObjectKind::Calendar, "K").value();
    auto task = dated(doc, cal, "Raport", kNow + 5 * kDayMs);
    CHECK(deadlines(doc, kNow).size() == 1);
    CHECK(doc.setAnchor(task, kNow + 2 * kDayMs).ok());  // shown from two days on
    CHECK(deadlines(doc, kNow).empty());
    CHECK(deadlines(doc, kNow + 3 * kDayMs).size() == 1);
    CHECK(timelinePlace(doc, *doc.find(task), kNow).mode == TimelinePlace::Mode::OnAxis);  // the timeline ignores it
    CHECK(undoneTasksInside(doc, t).size() == 1);
}

TEST(timeline_settings_round_trip) {
    TimeMs now = kNow;
    Document doc("d", [&] { return now; });
    auto tl = doc.ensureTimeline().value();
    CHECK(doc.setFadeHours(tl, 6).ok());
    CHECK(doc.setFadeHours(tl, 24).ok());  // 24 is the default (never)
    CHECK(doc.find(tl)->fadeHours == 0);
    CHECK(doc.setFadeHours(tl, 5).ok());
    CHECK(doc.setDayStartHour(tl, 5).ok());
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto agenda = doc.create(kRootId, ObjectKind::Agenda, "Terminy").value();
    CHECK(doc.setSelection(agenda, {cal, cal}).ok());
    CHECK(doc.find(agenda)->selection.size() == 1);
    auto e = doc.create(tl, ObjectKind::Event, "E").value();
    auto n = doc.create(tl, ObjectKind::Note, "N").value();
    CHECK(doc.setAnchor(n, kNow + kDayMs).ok());
    CHECK(doc.setDone(n, true).ok());

    auto back = deserializeDocument(serializeDocument(doc), "d", fixedClock());
    REQUIRE(back.ok());
    const Document& b = back.value();
    CHECK(b.timeline()->fadeHours == 5);
    CHECK(b.timeline()->dayStartHour == 5);
    CHECK((b.find(agenda)->selection == std::vector<ObjectId>{cal}));
    CHECK(b.find(e)->kind == ObjectKind::Event);
    CHECK(b.find(n)->anchorMs == kNow + kDayMs);
    CHECK(b.find(n)->doneMs == kNow);
    CHECK(b.validate().empty());
}

TEST(days_of_the_old_week_move_to_the_timeline_on_load) {
    const TimeMs day = startOfLocalDay(kNow);
    auto obj = [](ObjectId id, ObjectKind kind, ObjectId parent, std::vector<ObjectId> kids) {
        Object o;
        o.id = std::move(id);
        o.kind = kind;
        o.parent = std::move(parent);
        o.children = std::move(kids);
        return o;
    };
    const ObjectId w(32, 'a'), d(32, 'b'), e(32, 'c'), t(32, 'd'), l(32, 'e');
    std::vector<Object> objects;
    objects.push_back(obj(kRootId, ObjectKind::Task, "", {w}));
    objects.push_back(obj(w, ObjectKind::Timeline, kRootId, {d}));
    Object dayObj = obj(d, ObjectKind::Day, w, {e, t, l});
    dayObj.schedule = Schedule{day, day + kDayMs, true};
    objects.push_back(dayObj);
    Object ev = obj(e, ObjectKind::Event, d, {});
    ev.schedule = Schedule{day + 9 * kHourMs, day + 10 * kHourMs, false};
    objects.push_back(ev);
    objects.push_back(obj(t, ObjectKind::Task, d, {}));
    objects.push_back(obj(l, ObjectKind::TaskList, d, {}));
    Document doc = Document::fromObjects(std::move(objects), "d", fixedClock());
    CHECK(!doc.find(d));
    CHECK(doc.find(e)->parent == w);
    CHECK(doc.find(t)->parent == w);
    CHECK(doc.find(t)->anchorMs == day);  // from the day it was on
    CHECK(doc.find(l)->parent == w);  // a list stands on the timeline too
    CHECK(doc.find(l)->anchorMs == day);
    CHECK(doc.validate().empty());
}
