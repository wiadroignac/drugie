#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"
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
    CHECK(!doc.setDone(note, true).ok());
    CHECK(!doc.setSchedule(note, Schedule{0, 1, false}).ok());
    CHECK(doc.setPosition(note, Position{1, 2}).ok());  // widgets sit on the task canvas
    auto map = doc.create(kRootId, ObjectKind::MindMap, "M").value();
    auto a = doc.create(map, ObjectKind::MindNode, "a").value();
    auto b = doc.create(map, ObjectKind::MindNode, "b").value();
    CHECK(!doc.setPosition(a, Position{1, 2}).ok());  // thoughts are laid out by the fractal
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    auto task = doc.create(list, ObjectKind::Task, "t").value();
    CHECK(!doc.setPosition(task, Position{1, 2}).ok());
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
