#include <algorithm>

#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/core/Serialization.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"

using namespace drugie::core;

namespace {
bool has(const std::vector<ObjectId>& v, const ObjectId& id) { return std::find(v.begin(), v.end(), id) != v.end(); }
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

TEST(week_and_days_come_into_being_on_their_own) {
    Document doc("d", fixedClock());
    CHECK(!doc.week());
    CHECK(!doc.create(kRootId, ObjectKind::Week, "W").ok());
    auto w = doc.ensureWeek().value();
    CHECK(doc.ensureWeek().value() == w);
    CHECK(doc.week()->id == w);
    const TimeMs today = startOfLocalDay(kNow);
    auto d = doc.ensureDay(kNow).value();
    CHECK(doc.ensureDay(today + 3 * kHourMs).value() == d);
    CHECK(doc.find(d)->schedule->startMs == today);
    CHECK(doc.find(d)->schedule->allDay);
    CHECK(dayOf(doc, today)->id == d);
    auto earlier = doc.ensureDay(kNow - kDayMs).value();
    CHECK((doc.find(w)->children == std::vector<ObjectId>{earlier, d}));  // in date order
    CHECK(!doc.create(w, ObjectKind::Day, "x").ok());
    CHECK(!doc.move(d, kRootId, 0).ok());
    CHECK(!doc.move(w, doc.create(kRootId, ObjectKind::Task, "T").value(), 0).ok());

    // An event goes on its day, at 9:00 unless set.
    auto e = doc.create(d, ObjectKind::Event, "Spotkanie").value();
    CHECK(doc.find(e)->schedule->startMs == today + 9 * kHourMs);
    CHECK(!doc.create(kRootId, ObjectKind::Event, "x").ok());  // only on a day
    CHECK(doc.validate().empty());
}

TEST(tasks_on_a_day_come_from_anywhere) {
    Document doc("d", fixedClock());
    auto c1 = doc.create(kRootId, ObjectKind::Calendar, "A").value();
    auto t = doc.create(kRootId, ObjectKind::Task, "T").value();
    auto c2 = doc.create(t, ObjectKind::Calendar, "B").value();
    const TimeMs today = startOfLocalDay(kNow);
    auto x = dated(doc, c1, "x", today + 15 * kHourMs);
    auto y = dated(doc, c2, "y", today + 8 * kHourMs);
    (void)dated(doc, c2, "z", today + kDayMs + 8 * kHourMs);
    const auto on = tasksOnDay(doc, today);
    REQUIRE(on.size() == 2);
    CHECK(on[0]->id == y);
    CHECK(on[1]->id == x);
}

TEST(week_settings_and_selections_round_trip) {
    Document doc("d", fixedClock());
    auto w = doc.ensureWeek().value();
    CHECK(doc.setFadeHours(w, 6).ok());
    CHECK(doc.setStartHere(w, true).ok());
    CHECK(doc.setFadeHours(w, 24).ok());  // 24 is the default (never)
    CHECK(doc.find(w)->fadeHours == 0);
    CHECK(doc.setFadeHours(w, 5).ok());
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto agenda = doc.create(kRootId, ObjectKind::Agenda, "Terminy").value();
    CHECK(doc.setSelection(agenda, {cal, cal}).ok());
    CHECK(doc.find(agenda)->selection.size() == 1);
    CHECK(!doc.setSelection(w, {cal}).ok());
    auto d = doc.ensureDay(kNow).value();
    auto e = doc.create(d, ObjectKind::Event, "E").value();

    auto back = deserializeDocument(serializeDocument(doc), "d", fixedClock());
    REQUIRE(back.ok());
    const Document& b = back.value();
    CHECK(b.week()->fadeHours == 5);
    CHECK(b.week()->startHere);
    CHECK((b.find(agenda)->selection == std::vector<ObjectId>{cal}));
    CHECK(b.find(e)->kind == ObjectKind::Event);
    CHECK(b.find(d)->schedule == doc.find(d)->schedule);
    CHECK(b.validate().empty());
}
