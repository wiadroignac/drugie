#include "TestFramework.hpp"
#include "drugie/core/Document.hpp"
#include "drugie/core/Links.hpp"

using namespace drugie::core;

TEST(parse_links_with_and_without_label) {
    const ObjectId id(32, 'a');
    std::string text = "Zobacz " + makeLink(id, "Zakupy") + " oraz " + makeLink(kRootId) + ".";
    auto links = findLinks(text);
    REQUIRE(links.size() == 2);
    CHECK(links[0].target == id);
    CHECK(links[0].label == "Zakupy");
    CHECK(links[1].target == kRootId);
    CHECK(links[1].label.empty());
    auto segs = splitLinks(text);
    REQUIRE(segs.size() == 5);
    CHECK(segs[0].text == "Zobacz ");
    CHECK(segs[1].link == id);
    CHECK(segs[4].text == ".");
}

TEST(invalid_links_are_plain_text) {
    CHECK(findLinks("[[obj:nope|x]]").empty());
    CHECK(findLinks("[[obj:root").empty());
    CHECK(findLinks("[[obj:[[obj:root]]").size() == 1);
}

TEST(make_link_sanitises_label) {
    auto link = makeLink(kRootId, "a|b]c");
    CHECK(link == "[[obj:root|abc]]");
}

TEST(insert_link_respects_utf8) {
    std::string text = "ż";  // 2 bytes
    auto out = insertLink(text, 1, kRootId);
    CHECK(out == "[[obj:root]]ż");
}

TEST(body_links_produce_backlinks) {
    Document doc;
    auto note = doc.create(kRootId, ObjectKind::Note, "N").value();
    auto list = doc.create(kRootId, ObjectKind::TaskList, "L").value();
    CHECK(doc.setBody(note, "patrz " + makeLink(list, "lista")).ok());
    CHECK(doc.backlinks(list) == std::vector<ObjectId>{note});
    CHECK(doc.outgoingLinks(note) == std::vector<ObjectId>{list});
    CHECK(doc.remove(list).ok());
    CHECK(doc.outgoingLinks(note).empty());  // dangling links are hidden
}
