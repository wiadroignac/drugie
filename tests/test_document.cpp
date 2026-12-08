#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"

using namespace drugie::core;

namespace {
Document::Clock fakeClock(TimeMs* t) {
    return [t] { return (*t)++; };
}
}  // namespace

TEST(reorder_changes_tile_order) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto a = doc.create(list, ObjectKind::Task, "A").value();
    auto b = doc.create(list, ObjectKind::Task, "B").value();
    auto c = doc.create(list, ObjectKind::Task, "C").value();
    CHECK(doc.reorder(c, 0).ok());
    CHECK((doc.find(list)->children == std::vector<ObjectId>{c, a, b}));
    CHECK(doc.reorder(c, 99).ok());  // clamps to the end
    CHECK((doc.find(list)->children == std::vector<ObjectId>{a, b, c}));
}

TEST(move_between_list_and_calendar_applies_date_rules) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "K").value();
    auto t = doc.create(list, ObjectKind::Task, "T").value();
    CHECK(!doc.find(t)->schedule);
    CHECK(doc.move(t, cal, 0).ok());
    CHECK(doc.find(t)->schedule.has_value());
    CHECK(!doc.setSchedule(t, std::nullopt).ok());  // calendar tasks must stay dated
    CHECK(doc.move(t, list, 0).ok());
    CHECK(!doc.find(t)->schedule);
    CHECK(doc.validate().empty());
    // Taken out of a calendar onto a canvas, a task loses its date too.
    CHECK(doc.move(t, cal, 0).ok());
    CHECK(doc.move(t, kRootId, 0).ok());
    CHECK(!doc.find(t)->schedule);
}

TEST(move_into_own_subtree_is_a_cycle) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto t = doc.create(list, ObjectKind::Task, "T").value();
    auto inner = doc.create(t, ObjectKind::TaskList, "Inner").value();
    auto s = doc.move(list, t, 0);
    CHECK(!s.ok());
    // A list can never sit directly in a task's list... but the cycle check
    // must fire even for allowed kinds:
    auto t2 = doc.create(inner, ObjectKind::Task, "T2").value();
    auto inner2 = doc.create(t2, ObjectKind::TaskList, "Inner2").value();
    (void)inner2;
    auto s2 = doc.move(inner, t2, 0);
    CHECK(!s2.ok());
    CHECK(s2.error().code == ErrorCode::CycleDetected);
}

TEST(remove_tombstones_subtree) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto t = doc.create(list, ObjectKind::Task, "T").value();
    auto note = doc.create(t, ObjectKind::Note, "N").value();
    CHECK(doc.remove(list).ok());
    CHECK(doc.find(list) == nullptr);
    CHECK(doc.find(note) == nullptr);
    CHECK(doc.findIncludingDeleted(note)->deleted);
    CHECK(doc.root().children.empty());
    CHECK(!doc.remove(kRootId).ok());
    CHECK(doc.validate().empty());
}

TEST(mutations_bump_revision_and_notify) {
    TimeMs t = 1000;
    Document doc("dev-a", fakeClock(&t));
    int events = 0;
    int token = doc.addListener([&](const Change&) { ++events; });
    auto note = doc.create(kRootId, ObjectKind::Note, "N").value();
    const auto rev = doc.find(note)->rev;
    CHECK(doc.setBody(note, "treść").ok());
    CHECK(doc.find(note)->rev == rev + 1);
    CHECK(doc.find(note)->updatedBy == "dev-a");
    CHECK(events == 2);
    doc.removeListener(token);
    CHECK(doc.setTitle(note, "inny").ok());
    CHECK(events == 2);
}

TEST(kind_specific_fields_are_enforced) {
    Document doc;
    auto note = doc.create(kRootId, ObjectKind::Note, "N").value();
    CHECK(doc.setDone(note, true).ok());  // ticked off like a task (shown on the timeline)
    CHECK(!doc.setSchedule(note, Schedule{0, 1, false}).ok());
    auto map0 = doc.create(kRootId, ObjectKind::MindMap, "M0").value();
    CHECK(doc.setDone(map0, true).ok());  // on the timeline every element is ticked off
    CHECK(!doc.setDone(doc.create(map0, ObjectKind::MindNode, "n").value(), true).ok());
    CHECK(doc.setPosition(note, Position{1, 2}).ok());  // widgets sit on the task canvas
    auto map = doc.create(kRootId, ObjectKind::MindMap, "M").value();
    auto a = doc.create(map, ObjectKind::MindNode, "a").value();
    auto b = doc.create(map, ObjectKind::MindNode, "b").value();
    CHECK(!doc.setPosition(a, Position{1, 2}).ok());  // thoughts are laid out by the fractal
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto task = doc.create(list, ObjectKind::Task, "t").value();
    CHECK(doc.setPosition(task, Position{1, 2}).ok());  // tasks can be widgets on a canvas too
    CHECK(doc.connect(map, a, b).ok());
    CHECK(!doc.connect(map, a, note).ok());
    CHECK(doc.remove(b).ok());
    CHECK(doc.find(map)->connections.empty());
}

TEST(local_calendar_helpers) {
    CHECK(daysInMonth(2026, 2) == 28);
    CHECK(daysInMonth(2028, 2) == 29);
    CHECK(daysInMonth(2026, 12) == 31);
    CHECK(weekdayMondayFirst(2026, 12, 7) == 0);  // Monday
    CHECK(weekdayMondayFirst(2026, 12, 6) == 6);  // Sunday
    const TimeMs t = localTime(2026, 13, 1, 9, 30);  // rolls over to January
    CHECK((localDate(t) == LocalDate{2027, 1, 1}));
    CHECK(t - startOfLocalDay(t) == 9 * kHourMs + 30 * kMinuteMs);
}

TEST(map_attached_to_another_becomes_a_thought_and_back) {
    Document doc;
    auto a = doc.create(kRootId, ObjectKind::MindMap, "A").value();
    auto b = doc.create(kRootId, ObjectKind::MindMap, "B").value();
    auto bn = doc.create(b, ObjectKind::MindNode, "B1").value();
    auto note = doc.create(b, ObjectKind::Note, "Notatka B").value();
    REQUIRE(doc.setPosition(b, {10, 20}).ok());
    auto an = doc.create(a, ObjectKind::MindNode, "A1").value();

    REQUIRE(doc.moveAs(b, an, 0, ObjectKind::MindNode).ok());  // "doczep mapę B do myśli A1"
    CHECK(doc.find(b)->kind == ObjectKind::MindNode);
    CHECK(doc.find(b)->parent == an);
    CHECK(!doc.find(b)->position.has_value());
    CHECK(doc.find(bn)->parent == b);
    CHECK(doc.find(note)->parent == b);
    CHECK(!doc.moveAs(a, bn, 0, ObjectKind::MindNode).ok());  // into its own subtree
    CHECK(!doc.moveAs(b, kRootId, 0, ObjectKind::Note).ok());

    REQUIRE(doc.moveAs(b, kRootId, 0, ObjectKind::MindMap).ok());  // detached again
    CHECK(doc.find(b)->kind == ObjectKind::MindMap);
    CHECK(doc.find(b)->parent == kRootId);
    // Moving a sub-thought up to its grandparent is a plain move.
    REQUIRE(doc.move(bn, b, 0).ok());
    CHECK(doc.validate().empty());
}

TEST(super_task_wraps_a_task_in_a_list) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto t1 = doc.create(list, ObjectKind::Task, "Pierwsze").value();
    auto t2 = doc.create(list, ObjectKind::Task, "Drugie").value();
    auto r = doc.wrapInTask(t2, "Nadzadanie");
    REQUIRE(r.ok());
    CHECK(r.value() == t2);
    const auto kids = doc.children(list);
    REQUIRE(kids.size() == 2);
    CHECK(kids[0]->id == t1);
    CHECK(kids[1]->title == "Nadzadanie");
    CHECK(doc.find(t2)->parent == kids[1]->id);
    CHECK(doc.validate().empty());
}

TEST(the_former_general_task_becomes_a_task_on_the_timeline) {
    TimeMs now = 1'000'000;
    Document doc("d", [&] { return now; });
    CHECK(!doc.retireRootTask());  // nothing in the root: nothing to do
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto note = doc.create(kRootId, ObjectKind::Note, "N").value();
    REQUIRE(doc.setTitle(kRootId, "Zadanie ogólne").ok());
    REQUIRE(doc.setBody(kRootId, "Opis główny").ok());
    REQUIRE(doc.setBody(note, "Wróć do " + makeLink(kRootId, "głównego")).ok());
    REQUIRE(doc.addReference(note, kRootId).ok());

    now = 2'000'000;
    const auto task = doc.retireRootTask();
    REQUIRE(task.has_value());
    const ObjectId t = *task;
    REQUIRE(doc.timeline());
    CHECK((doc.root().children == std::vector<ObjectId>{doc.timeline()->id}));  // the root only holds it
    CHECK(doc.root().body.empty());
    CHECK(doc.find(t)->parent == doc.timeline()->id);
    CHECK(doc.find(t)->title == "Zadanie ogólne");
    CHECK(doc.find(t)->body == "Opis główny");
    CHECK(doc.find(t)->anchorMs == now);  // without a deadline, from now on
    CHECK(!doc.find(t)->schedule);
    CHECK(doc.find(list)->parent == t);
    CHECK(doc.find(note)->parent == t);
    CHECK(doc.find(note)->refs == std::vector<ObjectId>{t});
    CHECK(doc.find(note)->body == "Wróć do " + makeLink(t, "głównego"));
    CHECK(!doc.retireRootTask());  // once
    CHECK(doc.validate().empty());
}

TEST(list_rows_and_calendar_weeks_settings) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "Kalendarz").value();
    CHECK(doc.setRowLimit(list, 5).ok());
    CHECK(doc.find(list)->rowLimit == 5);
    CHECK(!doc.setRowLimit(cal, 5).ok());
    CHECK(doc.setWeeks(cal, 3).ok());
    CHECK(doc.find(cal)->weeks == 3);
    CHECK(doc.setDescPosition(kRootId, {1, 2}).ok());
    CHECK(!doc.setDescPosition(list, {1, 2}).ok());
    auto note = doc.create(kRootId, ObjectKind::Note, "Notatka").value();
    CHECK(doc.setSize(note, Size{300, 200}).ok());
    CHECK(doc.find(note)->size == (Size{300, 200}));
    CHECK(!doc.setSize(list, Size{300, 200}).ok());
    CHECK(!doc.setSize(note, Size{0, 200}).ok());
    CHECK(doc.setSize(note, std::nullopt).ok());
    CHECK(!doc.find(note)->size);
}
