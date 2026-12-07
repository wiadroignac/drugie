#include "TestFramework.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Serialization.hpp"

using namespace drugie::core;

TEST(json_roundtrip_handles_unicode_and_escapes) {
    auto v = json::parse(R"({"a":"zażółć \"gęślą\" ą 😀","n":-12,"f":1.5,"l":[true,null]})");
    REQUIRE(v.ok());
    CHECK(v.value()["a"].asString() == "zażółć \"gęślą\" ą \xF0\x9F\x98\x80");
    CHECK(v.value()["n"].asInt() == -12);
    CHECK(v.value()["f"].asDouble() == 1.5);
    CHECK(v.value()["l"].asArray().size() == 2);
    auto again = json::parse(json::stringify(v.value()));
    REQUIRE(again.ok());
    CHECK(again.value()["a"].asString() == v.value()["a"].asString());
}

TEST(json_rejects_garbage) {
    CHECK(!json::parse("{").ok());
    CHECK(!json::parse("[1,]").ok());
    CHECK(!json::parse("\"abc").ok());
    CHECK(!json::parse("{} x").ok());
}

TEST(document_roundtrip_preserves_everything) {
    Document doc("phone");
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto t1 = doc.create(list, ObjectKind::Task, "Pierwsze").value();
    auto t2 = doc.create(list, ObjectKind::Task, "Drugie").value();
    CHECK(doc.setDone(t2, true).ok());
    auto cal = doc.create(kRootId, ObjectKind::Calendar, "Kalendarz").value();
    auto dated = doc.create(cal, ObjectKind::Task, "Spotkanie").value();
    auto map = doc.create(kRootId, ObjectKind::MindMap, "Mapa").value();
    auto n1 = doc.create(map, ObjectKind::MindNode, "a").value();
    auto n2 = doc.create(map, ObjectKind::MindNode, "b").value();
    CHECK(doc.connect(map, n1, n2).ok());
    CHECK(doc.addReference(n1, t1).ok());
    auto note = doc.create(kRootId, ObjectKind::Note, "Notatka").value();
    CHECK(doc.setPosition(note, Position{296, 16}).ok());
    CHECK(doc.setBody(note, "Link: " + makeLink(dated, "spotkanie") + "\nnowa linia").ok());
    auto gone = doc.create(kRootId, ObjectKind::Note, "Usunięta").value();
    CHECK(doc.remove(gone).ok());
    CHECK(doc.reorder(t2, 0).ok());
    CHECK(doc.setRowLimit(list, 4).ok());
    CHECK(doc.setWeeks(cal, 2).ok());
    CHECK(doc.setSize(note, Size{320, 180}).ok());
    CHECK(doc.setDescPosition(kRootId, Position{0, -120}).ok());

    const std::string text = serializeDocument(doc);
    std::vector<std::string> repairs;
    auto loaded = deserializeDocument(text, "desktop", {}, &repairs);
    REQUIRE(loaded.ok());
    const Document& d = loaded.value();
    CHECK(repairs.empty());
    CHECK(d.validate().empty());
    CHECK(d.liveCount() == doc.liveCount());
    CHECK((d.find(list)->children == std::vector<ObjectId>{t2, t1}));
    CHECK(d.find(t2)->done);
    CHECK(d.find(dated)->schedule == doc.find(dated)->schedule);
    CHECK(d.find(map)->connections.size() == 1);
    CHECK(d.find(n1)->refs == std::vector<ObjectId>{t1});
    CHECK(d.find(note)->position == doc.find(note)->position);
    CHECK(d.find(note)->body == doc.find(note)->body);
    CHECK(d.find(gone) == nullptr);
    CHECK(d.findIncludingDeleted(gone) && d.findIncludingDeleted(gone)->deleted);
    CHECK(d.find(note)->rev == doc.find(note)->rev);
    CHECK(d.find(list)->rowLimit == 4);
    CHECK(d.find(cal)->weeks == 2);
    CHECK(d.find(note)->size == doc.find(note)->size);
    CHECK(d.root().descPosition == doc.root().descPosition);
    CHECK(serializeDocument(d).find("\"deviceId\": \"desktop\"") != std::string::npos);
}

TEST(loading_repairs_rule_violations) {
    // A hand-edited file where a list was put inside a mind node and a note is orphaned.
    const std::string listId(32, '1'), mapId(32, '2'), nodeId(32, '3'), noteId(32, '4');
    const std::string text = R"({"format":"drugie","schemaVersion":1,"objects":[
      {"id":"root","kind":"task","parent":"","children":[")" + mapId + R"("]},
      {"id":")" + mapId + R"(","kind":"mindmap","parent":"root","children":[")" + nodeId + R"("]},
      {"id":")" + nodeId + R"(","kind":"mindnode","parent":")" + mapId + R"(","children":[")" + listId + R"("]},
      {"id":")" + listId + R"(","kind":"list","parent":")" + nodeId + R"(","children":[]},
      {"id":")" + noteId + R"(","kind":"note","parent":"missing00000000000000000000000000","children":[]},
      {"id":"bad","kind":"note"}
    ]})";
    std::vector<std::string> repairs;
    auto loaded = deserializeDocument(text, "x", {}, &repairs);
    REQUIRE(loaded.ok());
    const Document& d = loaded.value();
    CHECK(d.validate().empty());
    CHECK(!repairs.empty());
    CHECK(d.find(listId)->parent == kRootId);  // rescued into the root
    CHECK(d.find(noteId)->parent == kRootId);
    CHECK(d.find(nodeId)->children.empty());
}

TEST(rejects_unknown_version) {
    auto r = deserializeDocument(R"({"format":"drugie","schemaVersion":99,"objects":[]})", "x");
    CHECK(!r.ok());
    CHECK(r.error().code == ErrorCode::UnsupportedVersion);
}
