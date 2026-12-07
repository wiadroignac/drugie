#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"

using namespace drugie::core;

TEST(root_is_a_task_that_can_create_every_structure) {
    Document doc;
    CHECK(doc.root().kind == ObjectKind::Task);
    CHECK(doc.create(kRootId, ObjectKind::TaskList, "Lista").ok());
    CHECK(doc.create(kRootId, ObjectKind::Calendar, "Kalendarz").ok());
    CHECK(doc.create(kRootId, ObjectKind::MindMap, "Mapa").ok());
    CHECK(doc.create(kRootId, ObjectKind::Note, "Notatka").ok());
    CHECK(doc.children(kRootId).size() == 4);
    CHECK(doc.validate().empty());
}

TEST(task_canvas_holds_other_tasks) {
    Document doc;
    auto r = doc.create(kRootId, ObjectKind::Task, "Równorzędne");
    REQUIRE(r.ok());
    CHECK(doc.create(r.value(), ObjectKind::TaskList, "Lista").ok());
    CHECK(doc.validate().empty());
}

TEST(nested_tasks_contain_structures_recursively) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto task = doc.create(list, ObjectKind::Task, "Zadanie").value();
    auto inner = doc.create(task, ObjectKind::Calendar, "Kalendarz w zadaniu");
    REQUIRE(inner.ok());
    auto dated = doc.create(inner.value(), ObjectKind::Task, "Terminowe").value();
    CHECK(doc.find(dated)->schedule.has_value());
    CHECK(doc.create(task, ObjectKind::MindMap, "Mapa").ok());
    CHECK(doc.pathTo(dated).size() == 5);
}

TEST(mind_nodes_never_contain_task_structures) {
    Document doc;
    auto map = doc.create(kRootId, ObjectKind::MindMap, "Mapa").value();
    auto node = doc.create(map, ObjectKind::MindNode, "Myśl").value();
    CHECK(!doc.create(node, ObjectKind::TaskList, "x").ok());
    CHECK(!doc.create(node, ObjectKind::Calendar, "x").ok());
    CHECK(!doc.create(node, ObjectKind::Task, "x").ok());
    CHECK(!doc.create(map, ObjectKind::Task, "x").ok());
    CHECK(doc.create(map, ObjectKind::Note, "Notatka przy mapie").ok());
    // A thought is a branch (sub-thoughts) or a leaf, plus any number of notes;
    // it never holds whole maps.
    CHECK(!doc.create(node, ObjectKind::MindMap, "Podmapa").ok());
    auto branch = doc.create(node, ObjectKind::MindNode, "Odgałęzienie");
    REQUIRE(branch.ok());
    CHECK(doc.create(branch.value(), ObjectKind::MindNode, "Głębsza myśl").ok());
    CHECK(doc.create(node, ObjectKind::Note, "Notatka 1").ok());
    CHECK(doc.create(node, ObjectKind::Note, "Notatka 2").ok());
}

TEST(mind_node_can_reference_tasks) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto task = doc.create(list, ObjectKind::Task, "Zadanie").value();
    auto map = doc.create(kRootId, ObjectKind::MindMap, "Mapa").value();
    auto node = doc.create(map, ObjectKind::MindNode, "Myśl").value();
    CHECK(doc.addReference(node, task).ok());
    CHECK(doc.addReference(node, list).ok());
    CHECK(doc.find(node)->refs.size() == 2);
    CHECK(doc.backlinks(task) == std::vector<ObjectId>{node});
    CHECK(doc.find(task)->parent == list);  // reference does not change ownership
}

TEST(moving_into_mind_map_is_rejected) {
    Document doc;
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto map = doc.create(kRootId, ObjectKind::MindMap, "Mapa").value();
    auto node = doc.create(map, ObjectKind::MindNode, "Myśl").value();
    auto s = doc.move(list, node, 0);
    CHECK(!s.ok());
    CHECK(s.error().code == ErrorCode::NestingViolation);
    CHECK(doc.find(list)->parent == kRootId);
}

TEST(notes_are_leaves) {
    Document doc;
    auto note = doc.create(kRootId, ObjectKind::Note, "N").value();
    for (ObjectKind k : kAllKinds) CHECK(!doc.create(note, k, "x").ok());
}
