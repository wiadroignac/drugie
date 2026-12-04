// Drives the app layer with simulated touch input and a fake renderer
// (no SDL), to check the start-screen flows end to end.

#include <map>
#include <string>

#include "TestFramework.hpp"
#include "drugie/app/App.hpp"

using namespace drugie;
using core::kRootId;
using core::ObjectKind;

namespace {

class FakeRenderer final : public ui::Renderer {
public:
    std::map<std::string, ui::Vec2> textPos;  // first position each string was drawn at in a frame

    void clear(ui::Color) override { textPos.clear(); }
    void fillRect(const ui::Rect&, ui::Color) override {}
    void fillRoundedRect(const ui::Rect&, float, ui::Color) override {}
    void drawLine(ui::Vec2, ui::Vec2, float, ui::Color) override {}
    void drawText(std::string_view t, ui::Vec2 p, ui::TextStyle, ui::Color) override { textPos.emplace(std::string(t), p); }
    ui::Vec2 measureText(std::string_view t, ui::TextStyle s) override {
        return {8.f * static_cast<float>(t.size()), lineHeight(s)};
    }
    float lineHeight(ui::TextStyle) override { return 20.f; }
    void pushClip(const ui::Rect&) override {}
    void popClip() override {}
};

class FakeTextInput final : public ui::TextInputService {
public:
    bool active = false;
    void startTextInput(const ui::Rect&) override { active = true; }
    void stopTextInput() override { active = false; }
};

struct Harness {
    core::Document doc;
    FakeTextInput input;
    FakeRenderer renderer;
    app::App app{doc, input};
    ui::TimeMs t = 1000;

    Harness() {
        app.setViewport(400.f, 800.f, {});
        frame();
    }
    void frame() {
        app.update(t);
        app.render(renderer);
    }
    void pointer(ui::PointerEvent::Type type, ui::Vec2 p) { app.onPointer({type, 1, p, t}); }
    void tap(ui::Vec2 p) {
        pointer(ui::PointerEvent::Type::Down, p);
        t += 60;
        pointer(ui::PointerEvent::Type::Up, p);
        t += 16;
        frame();
    }
    // Centre of the line where `text` was drawn.
    ui::Vec2 where(const std::string& text) const {
        auto it = renderer.textPos.find(text);
        return it == renderer.textPos.end() ? ui::Vec2{-1, -1} : ui::Vec2{it->second.x + 4.f, it->second.y + 10.f};
    }
};

}  // namespace

TEST(app_create_list_from_start_screen_with_touch) {
    Harness h;
    // FAB sits in the bottom-right corner (16 dp margin, 60 dp size).
    h.tap({400.f - 16.f - 30.f, 800.f - 16.f - 30.f});
    const ui::Vec2 listRow = h.where("Lista");
    REQUIRE(listRow.y > 0);  // the create sheet offers every kind allowed in a task
    CHECK(h.where("Kalendarz").y > 0);
    CHECK(h.where("Mapa myśli").y > 0);
    CHECK(h.where("Notatka").y > 0);

    h.tap(listRow);
    CHECK(h.input.active);  // naming editor opened the keyboard
    h.app.onText({"Zakupy"});
    h.app.onKey({ui::Key::Enter});
    h.frame();
    CHECK(!h.input.active);

    auto kids = h.doc.children(kRootId);
    REQUIRE(kids.size() == 1);
    CHECK(kids[0]->kind == ObjectKind::TaskList);
    CHECK(kids[0]->title == "Zakupy");

    // Tapping the tile opens its inner view; Back returns to the start screen.
    h.tap(h.where("Zakupy"));
    CHECK(h.app.currentId() == kids[0]->id);
    CHECK(h.app.back());
    CHECK(h.app.currentId() == kRootId);
    CHECK(!h.app.back());
}

TEST(app_long_press_drag_reorders_tiles) {
    Harness h;
    auto list = h.doc.create(kRootId, ObjectKind::TaskList, "Lista").value();
    auto a = h.doc.create(list, ObjectKind::Task, "Alfa").value();
    auto b = h.doc.create(list, ObjectKind::Task, "Beta").value();
    auto c = h.doc.create(list, ObjectKind::Task, "Gamma").value();
    h.app.navigateTo(list);
    h.frame();

    const ui::Vec2 start = h.where("Alfa");
    const ui::Vec2 target = h.where("Gamma");
    REQUIRE(start.y > 0 && target.y > start.y);

    h.pointer(ui::PointerEvent::Type::Down, start);
    h.t += 500;  // hold past the long-press delay
    h.frame();
    for (int i = 1; i <= 10; ++i) {
        h.t += 16;
        h.pointer(ui::PointerEvent::Type::Move, {start.x, start.y + (target.y - start.y) * i / 10.f});
        h.frame();
    }
    h.pointer(ui::PointerEvent::Type::Up, target);
    h.frame();
    CHECK((h.doc.find(list)->children == std::vector<core::ObjectId>{b, c, a}));
}

TEST(app_drag_to_top_bar_deletes) {
    Harness h;
    auto note = h.doc.create(kRootId, ObjectKind::Note, "Do usunięcia").value();
    h.frame();
    const ui::Vec2 start = h.where("Do usunięcia");
    REQUIRE(start.y > 0);
    h.pointer(ui::PointerEvent::Type::Down, start);
    h.t += 500;
    h.frame();
    h.pointer(ui::PointerEvent::Type::Move, {start.x, 20.f});
    h.frame();
    h.pointer(ui::PointerEvent::Type::Up, {start.x, 20.f});
    h.frame();
    CHECK(h.doc.find(note) == nullptr);
}

TEST(app_tap_on_body_link_navigates) {
    Harness h;
    auto list = h.doc.create(kRootId, ObjectKind::TaskList, "Cel").value();
    (void)h.doc.setBody(kRootId, "Idź do [[obj:" + list + "|stara nazwa]] teraz");
    h.frame();
    const ui::Vec2 link = h.where("Cel");  // link shows the target's current title (body is drawn above tiles)
    REQUIRE(link.y > 0);
    h.tap(link);
    CHECK(h.app.currentId() == list);
}
