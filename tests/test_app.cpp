// Drives the app layer with simulated touch input and a fake renderer
// (no SDL), to check the start-screen flows end to end.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>

#include "TestFramework.hpp"
#include "drugie/app/App.hpp"
#include "drugie/app/CanvasLayout.hpp"
#include "drugie/app/TimelineScreen.hpp"
#include "drugie/app/TimetableScreen.hpp"
#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"
#include "drugie/core/Views.hpp"

using namespace drugie;
using core::kRootId;
using core::ObjectKind;

namespace {

class FakeRenderer final : public ui::Renderer {
public:
    std::map<std::string, ui::Vec2> textPos;  // first position each string was drawn at in a frame
    std::map<std::string, float> textScale;   // scale of strings drawn with drawTextScaled
    std::map<std::string, int> textAlpha;     // opacity each string was last drawn with

    void clear(ui::Color) override {
        textPos.clear();
        textScale.clear();
        textAlpha.clear();
    }
    void drawTextScaled(std::string_view t, ui::Vec2 p, ui::TextStyle s, ui::Color c, float scale) override {
        textScale.emplace(std::string(t), scale);
        drawText(t, p, s, c);
    }
    void fillRect(const ui::Rect&, ui::Color) override {}
    void fillRoundedRect(const ui::Rect&, float, ui::Color) override {}
    void drawLine(ui::Vec2, ui::Vec2, float, ui::Color) override {}
    void drawText(std::string_view t, ui::Vec2 p, ui::TextStyle, ui::Color c) override {
        textPos.emplace(std::string(t), p);
        textAlpha[std::string(t)] = c.a;
    }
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
    core::ObjectId home;  // a task on the timeline, whose canvas the tests start on

    // The app starts on the timeline (see the app_timeline_* tests); these
    // tests open the canvas of a task there.
    Harness() {
        app.setViewport(400.f, 800.f, {});
        home = doc.create(doc.timeline()->id, ObjectKind::Task, "Dom").value();
        app.navigateTo(home);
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

TEST(app_cancel_while_naming_creates_nothing) {
    Harness h;
    h.tap({400.f - 16.f - 30.f, 800.f - 16.f - 30.f});
    h.tap(h.where("Notatka"));
    REQUIRE(h.input.active);
    CHECK(h.doc.children(h.home).empty());  // not created before the name is confirmed
    h.app.onText({"Szkic"});
    h.tap(h.where("Anuluj"));
    CHECK(!h.input.active);
    CHECK(h.doc.children(h.home).empty());
    h.tap({400.f - 16.f - 30.f, 800.f - 16.f - 30.f});
    h.tap(h.where("Notatka"));
    h.app.onKey({ui::Key::Back});
    h.frame();
    CHECK(h.doc.children(h.home).empty());
}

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

    auto kids = h.doc.children(h.home);
    REQUIRE(kids.size() == 1);
    CHECK(kids[0]->kind == ObjectKind::TaskList);
    CHECK(kids[0]->title == "Zakupy");

    // Tapping the tile opens its inner view; Back returns to the root task, then the timeline.
    h.tap(h.where("Zakupy"));
    CHECK(h.app.currentId() == kids[0]->id);
    CHECK(h.app.back());
    CHECK(h.app.currentId() == h.home);
    CHECK(h.app.back());
    CHECK(h.doc.find(h.app.currentId())->kind == ObjectKind::Timeline);
    CHECK(!h.app.back());
}

TEST(app_long_press_drag_reorders_tiles) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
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
    auto note = h.doc.create(h.home, ObjectKind::Note, "Do usunięcia").value();
    h.frame();
    const ui::Vec2 start = h.where("Do usunięcia");
    REQUIRE(start.y > 0);
    h.pointer(ui::PointerEvent::Type::Down, start);
    h.t += 500;
    h.frame();
    // The trash is the bar right of the pull-out square in its left corner.
    h.pointer(ui::PointerEvent::Type::Move, {250.f, 20.f});
    h.frame();
    h.pointer(ui::PointerEvent::Type::Up, {250.f, 20.f});
    h.frame();
    CHECK(h.doc.find(note) == nullptr);
}

TEST(app_tap_on_body_link_navigates) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Cel").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "Notatka").value();
    (void)h.doc.setBody(note, "Idź do [[obj:" + list + "|stara nazwa]] teraz");
    h.app.navigateTo(note);
    h.frame();
    const ui::Vec2 link = h.where("Cel");  // link shows the target's current title
    REQUIRE(link.y > 0);
    h.tap(link);
    CHECK(h.app.currentId() == list);
}

namespace {
// Long-presses `from` and drags the finger to `to`.
void longPressDrag(Harness& h, ui::Vec2 from, ui::Vec2 to) {
    h.pointer(ui::PointerEvent::Type::Down, from);
    h.t += 500;
    h.frame();
    for (int i = 1; i <= 10; ++i) {
        h.t += 16;
        h.pointer(ui::PointerEvent::Type::Move, {from.x + (to.x - from.x) * i / 10.f, from.y + (to.y - from.y) * i / 10.f});
        h.frame();
    }
    h.pointer(ui::PointerEvent::Type::Up, to);
    h.frame();
}
}  // namespace

TEST(app_canvas_moves_task_between_lists) {
    Harness h;
    auto a = h.doc.create(h.home, ObjectKind::TaskList, "Lista A").value();
    auto b = h.doc.create(h.home, ObjectKind::TaskList, "Lista B").value();
    auto a1 = h.doc.create(a, ObjectKind::Task, "Alfa").value();
    (void)h.doc.create(a, ObjectKind::Task, "Beta");
    auto b1 = h.doc.create(b, ObjectKind::Task, "Gamma").value();
    h.frame();
    const ui::Vec2 from = h.where("Alfa");
    const ui::Vec2 to = h.where("Gamma");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, {from.x + 40.f, from.y}, {to.x + 40.f, to.y + 15.f});  // just below "Gamma"
    CHECK(h.doc.find(a1)->parent == b);
    CHECK((h.doc.find(b)->children == std::vector<core::ObjectId>{b1, a1}));
}

TEST(app_canvas_widgets_keep_padding_after_drag) {
    Harness h;
    (void)h.doc.create(h.home, ObjectKind::TaskList, "Pierwsza");  // empty list: 264 x 94
    (void)h.doc.create(h.home, ObjectKind::Note, "Druga");         // empty note: 264 x 96
    auto third = h.doc.create(h.home, ObjectKind::Note, "Trzecia").value();
    h.frame();
    const ui::Vec2 from = h.where("Trzecia");
    REQUIRE(from.y > 0);
    const core::Position before = *h.doc.find(third)->position;
    longPressDrag(h, from, {from.x + 150.f, from.y + 260.f});
    REQUIRE(h.doc.find(third) != nullptr);
    CHECK(!(*h.doc.find(third)->position == before));
    std::vector<app::canvas::Item> items;
    for (const core::Object* o : h.doc.children(h.home)) {
        REQUIRE(o->position.has_value());
        const float height = o->kind == ObjectKind::TaskList ? 94.f : 96.f;
        items.push_back({o->id, {o->position->x, o->position->y, 264.f, height}});
    }
    REQUIRE(items.size() == 3);
    for (std::size_t i = 0; i < items.size(); ++i) {
        CHECK(app::canvas::hasNeighbour(items, i));
        for (std::size_t j = i + 1; j < items.size(); ++j) CHECK(!app::canvas::colliding(items[i].rect, items[j].rect));
    }
}

TEST(app_canvas_drop_on_top_bar_deletes_task) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
    auto t = h.doc.create(list, ObjectKind::Task, "Do kosza").value();
    h.frame();
    const ui::Vec2 from = h.where("Do kosza");
    REQUIRE(from.y > 0);
    longPressDrag(h, {from.x + 40.f, from.y}, {200.f, 20.f});
    CHECK(h.doc.find(t) == nullptr);
}

TEST(app_fractal_tap_opens_branch_map) {
    Harness h;
    auto map = h.doc.create(h.home, ObjectKind::MindMap, "Mapa").value();
    auto idea = h.doc.create(map, ObjectKind::MindNode, "Pomysł").value();
    auto sub = h.doc.create(idea, ObjectKind::MindNode, "Szczegół").value();
    h.app.navigateTo(map);
    h.frame();
    REQUIRE(h.where("Pomysł").y > 0);
    h.tap(h.where("Pomysł"));
    CHECK(h.app.currentId() == idea);
    CHECK(!h.app.currentScreen().isDetails());
    // The new map is centred on the thought and shows only its own branches.
    CHECK(h.where("Szczegół").y > 0);
    CHECK(h.where("Mapa").y < 0 || h.where("Mapa").y < 80.f);  // only in the breadcrumb
    // Its text and links are above the map, its notes on the canvas around it.
    const ui::Vec2 text = h.where("Treść myśli");
    REQUIRE(text.y > 0);
    CHECK(text.y < h.where("Szczegół").y);
    REQUIRE(h.doc.create(idea, ObjectKind::Note, "Notatka obok").ok());
    h.frame();
    CHECK(h.where("Notatka obok").y > 0);
    (void)sub;
}

TEST(app_thought_canvas_moves_thought_up_and_detaches_it) {
    Harness h;
    auto map = h.doc.create(h.home, ObjectKind::MindMap, "Mapa").value();
    auto idea = h.doc.create(map, ObjectKind::MindNode, "Pomysł").value();
    auto sub = h.doc.create(idea, ObjectKind::MindNode, "Szczegół").value();
    h.app.moveThoughtUp(sub);
    CHECK(h.doc.find(sub)->parent == map);
    h.app.detachThought(sub);
    CHECK(h.doc.find(sub)->parent == h.home);
    CHECK(h.doc.find(sub)->kind == ObjectKind::MindMap);
    // ...and attached again: a map moved under a thought becomes a thought.
    h.app.navigateTo(idea);
    h.frame();
    REQUIRE(h.doc.moveAs(sub, idea, 0, ObjectKind::MindNode).ok());
    h.frame();
    CHECK(h.where("Szczegół").y > 0);
}

TEST(app_task_deadline_moves_it_into_the_calendar) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
    auto cal = h.doc.create(h.home, ObjectKind::Calendar, "Kal").value();
    auto task = h.doc.create(list, ObjectKind::Task, "Bez daty").value();
    h.app.navigateTo(task);
    h.frame();
    h.tap(h.where("Ustaw termin"));
    REQUIRE(h.where("Zapisz").y > 0);
    h.tap(h.where("Zapisz"));
    CHECK(h.doc.find(task)->parent == cal);
    CHECK(h.doc.find(task)->schedule.has_value());
}

TEST(app_super_task_of_a_timeline_task_from_its_card) {
    Harness h;
    auto note = h.doc.create(h.home, ObjectKind::Note, "Stara notatka").value();
    h.frame();
    h.tap(h.where("+ Nadzadanie"));
    REQUIRE(h.input.active);
    h.app.onText({"Wszystko"});
    h.app.onKey({ui::Key::Enter});
    h.frame();
    // The new task takes its place on the timeline and holds it.
    const core::Object* wrapper = h.doc.find(h.doc.find(h.home)->parent);
    REQUIRE(wrapper);
    CHECK(wrapper->title == "Wszystko");
    CHECK(wrapper->parent == h.doc.timeline()->id);
    CHECK(h.doc.find(note)->parent == h.home);
}

TEST(app_list_scrolls_inside_past_its_row_limit) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Długa").value();
    for (int i = 0; i < 12; ++i) REQUIRE(h.doc.create(list, ObjectKind::Task, "Z" + std::to_string(i)).ok());
    REQUIRE(h.doc.setRowLimit(list, 4).ok());
    h.frame();
    CHECK(h.where("Z3").y > 0);
    CHECK(h.where("Z4").y < 0);  // below the limit: hidden until scrolled
    const ui::Vec2 row = h.where("Z1");
    h.pointer(ui::PointerEvent::Type::Down, row);
    for (int i = 1; i <= 8; ++i) {
        h.t += 16;
        h.pointer(ui::PointerEvent::Type::Move, {row.x, row.y - 20.f * static_cast<float>(i)});
    }
    h.t += 16;
    h.pointer(ui::PointerEvent::Type::Up, {row.x, row.y - 160.f});
    h.frame();
    CHECK(h.where("Z0").y < 0);
    CHECK(h.where("Z5").y > 0);
}

TEST(app_ctrl_wheel_zooms_the_canvas) {
    Harness h;
    auto map = h.doc.create(h.home, ObjectKind::MindMap, "Mapa").value();
    REQUIRE(h.doc.create(map, ObjectKind::MindNode, "Gałąź").ok());
    h.frame();
    CHECK(h.where("Gałąź").y < 0);  // branch names are detail shown only up close
    const ui::Vec2 p = h.where("Mapa");
    for (int i = 0; i < 8; ++i) h.app.onScroll({p, 48.f, true});
    h.frame();
    CHECK(h.where("Gałąź").y > 0);
}

TEST(app_calendar_drag_event_to_another_day) {
    Harness h;
    auto cal = h.doc.create(h.home, ObjectKind::Calendar, "Kal").value();
    const core::LocalDate today = core::localDate(h.doc.now());
    const int day = today.day <= 14 ? 10 : 20;
    const int target = day + 2;
    auto ev = h.doc.create(cal, ObjectKind::Task, "Wizyta").value();
    const core::TimeMs start = core::localTime(today.year, today.month, day, 15, 30);
    REQUIRE(h.doc.setSchedule(ev, core::Schedule{start, start + core::kHourMs, false}).ok());
    h.app.navigateTo(cal);
    h.frame();
    const ui::Vec2 from = h.where("Wizyta");
    const ui::Vec2 to = h.where(std::to_string(target));
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, {to.x + 10.f, to.y + 20.f});
    const core::Object* o = h.doc.find(ev);
    REQUIRE(o->schedule.has_value());
    CHECK(core::localDate(o->schedule->startMs).day == target);
    CHECK(o->schedule->startMs - core::startOfLocalDay(o->schedule->startMs) == 15 * core::kHourMs + 30 * core::kMinuteMs);
}

TEST(app_details_remove_relation) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Cel").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "Notatka").value();
    REQUIRE(h.doc.addReference(note, list).ok());
    h.app.navigateTo(note);
    h.frame();
    const ui::Vec2 row = h.where("Cel");
    REQUIRE(row.y > 0);
    h.tap({400.f - 16.f - 22.f, row.y});  // the × at the end of the row
    CHECK(h.doc.find(note)->refs.empty());
    CHECK(h.app.currentId() == note);
}

TEST(app_canvas_long_press_near_edge_does_not_scroll_away) {
    Harness h;
    h.app.setViewport(300.f, 800.f, {});  // narrow: a card reaches the right edge
    auto a = h.doc.create(h.home, ObjectKind::TaskList, "Lewa").value();
    auto b = h.doc.create(h.home, ObjectKind::TaskList, "Prawa").value();
    (void)h.doc.create(a, ObjectKind::Task, "Alfa");
    auto g = h.doc.create(b, ObjectKind::Task, "Gamma").value();
    h.frame();
    const ui::Vec2 card = h.where("Gamma");
    const ui::Vec2 target = h.where("Alfa");
    REQUIRE(card.y > 0 && target.y > 0);
    const ui::Vec2 from{270.f, card.y};  // right screen edge, still on the row
    h.pointer(ui::PointerEvent::Type::Down, from);
    for (int i = 0; i < 90; ++i) {  // hold ~1.5 s without moving
        h.t += 16;
        h.frame();
    }
    for (int i = 1; i <= 10; ++i) {
        h.t += 16;
        h.pointer(ui::PointerEvent::Type::Move,
                  {from.x + (target.x - from.x) * i / 10.f, from.y + (target.y + 15.f - from.y) * i / 10.f});
        h.frame();
    }
    h.pointer(ui::PointerEvent::Type::Up, {target.x, target.y + 15.f});
    h.frame();
    CHECK(h.doc.find(g)->parent == a);
}

TEST(app_editor_caret_moves_and_edits_in_the_middle) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Cel").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "N").value();
    REQUIRE(h.doc.setBody(note, "abc def " + core::makeLink(list, "Cel") + " xyz").ok());
    h.app.navigateTo(list);  // the root canvas would also draw the body text
    h.frame();
    h.app.editBody(note);
    h.frame();

    // Tap at the start of "def": typing goes there, not at the end.
    const ui::Vec2 def = h.where("def ");
    REQUIRE(def.y > 0);
    h.tap({def.x - 4.f, def.y});
    h.app.onText({"X"});
    h.frame();
    h.app.onKey({ui::Key::Left});
    h.app.onKey({ui::Key::Backspace});  // removes the space before "X"
    h.app.onKey({ui::Key::Right});
    h.app.onText({"Y"});
    h.frame();

    // Right after the link: Backspace removes the whole link.
    h.app.onKey({ui::Key::End});
    for (int i = 0; i < 4; ++i) h.app.onKey({ui::Key::Left});  // " xyz" -> caret right after the link
    h.app.onKey({ui::Key::Backspace});
    h.app.onKey({ui::Key::Enter});  // single-line Enter would commit; body is multiline -> newline
    h.app.onText({"Z"});
    h.frame();
    // Save.
    h.tap(h.where("Zapisz"));
    CHECK(h.doc.find(note)->body == "abcXYdef \nZ xyz");
}

TEST(app_pinch_zooms_the_canvas) {
    Harness h;
    auto map = h.doc.create(h.home, ObjectKind::MindMap, "Mapa").value();
    REQUIRE(h.doc.create(map, ObjectKind::MindNode, "Gałąź").ok());
    h.frame();
    CHECK(h.where("Gałąź").y < 0);
    const ui::Vec2 c = h.where("Mapa");
    using T = ui::PointerEvent::Type;
    h.app.onPointer({T::Down, 1, {c.x - 20.f, c.y}, h.t});
    h.t += 30;
    h.app.onPointer({T::Down, 2, {c.x + 20.f, c.y}, h.t});
    for (int i = 1; i <= 10; ++i) {  // fingers move apart: 40 dp -> 240 dp
        h.t += 16;
        h.app.onPointer({T::Move, 1, {c.x - 20.f - 10.f * static_cast<float>(i), c.y}, h.t});
        h.app.onPointer({T::Move, 2, {c.x + 20.f + 10.f * static_cast<float>(i), c.y}, h.t});
    }
    h.app.onPointer({T::Up, 2, {c.x + 120.f, c.y}, h.t});
    h.app.onPointer({T::Up, 1, {c.x - 120.f, c.y}, h.t});
    h.frame();
    CHECK(h.where("Gałąź").y > 0);
    CHECK(h.app.currentId() == h.home);  // no tap / navigation from the pinch
}

TEST(app_canvas_drop_onto_task_card_nests_inside) {
    Harness h;
    auto task = h.doc.create(h.home, ObjectKind::Task, "Cel").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "Notka").value();
    h.frame();
    const ui::Vec2 from = h.where("Notka");
    const ui::Vec2 to = h.where("Cel");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, to);
    CHECK(h.doc.find(note)->parent == task);
}

TEST(app_canvas_drop_onto_list_row_middle_nests_task) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
    auto a = h.doc.create(list, ObjectKind::Task, "Alfa").value();
    auto b = h.doc.create(list, ObjectKind::Task, "Beta").value();
    h.frame();
    const ui::Vec2 from = h.where("Beta");
    const ui::Vec2 to = h.where("Alfa");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, {from.x + 40.f, from.y}, {to.x + 40.f, to.y});  // the middle of the row
    CHECK(h.doc.find(b)->parent == a);
}

TEST(app_pull_out_square_moves_element_one_level_up) {
    Harness h;
    auto task = h.doc.create(h.home, ObjectKind::Task, "Projekt").value();
    auto note = h.doc.create(task, ObjectKind::Note, "W środku").value();
    h.app.navigateTo(task);
    h.frame();
    CHECK(h.where("+ Nadzadanie").y < 0);  // only on a task on the timeline
    const ui::Vec2 from = h.where("W środku");
    REQUIRE(from.y > 0);
    longPressDrag(h, from, {20.f, 20.f});  // the square in the left corner of the bar
    CHECK(h.doc.find(note)->parent == h.home);
    // Out of a task on the timeline: onto the timeline.
    h.app.back();
    h.frame();
    const ui::Vec2 again = h.where("W środku");
    REQUIRE(again.y > 0);
    longPressDrag(h, again, {20.f, 20.f});
    CHECK(h.doc.find(note) != nullptr);
    CHECK(h.doc.find(note)->parent == h.doc.timeline()->id);
}

TEST(app_thought_dragged_onto_another_becomes_its_branch) {
    Harness h;
    auto map = h.doc.create(h.home, ObjectKind::MindMap, "Mapa").value();
    auto a = h.doc.create(map, ObjectKind::MindNode, "Pierwsza").value();
    auto b = h.doc.create(map, ObjectKind::MindNode, "Druga").value();
    h.app.navigateTo(map);
    h.frame();
    const ui::Vec2 from = h.where("Druga");
    const ui::Vec2 to = h.where("Pierwsza");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, to);
    CHECK(h.doc.find(b)->parent == a);
    // A long press released in place shows the thought's actions.
    h.frame();
    longPressDrag(h, h.where("Pierwsza"), h.where("Pierwsza"));
    CHECK(h.where("Dodaj odgałęzienie").y > 0);
}

TEST(app_note_corner_resizes_it) {
    Harness h;
    auto note = h.doc.create(h.home, ObjectKind::Note, "Rozciągana").value();
    h.frame();
    const ui::Vec2 title = h.where("Rozciągana");
    REQUIRE(title.y > 0);
    const ui::Vec2 corner{title.x - 11.f + 264.f - 10.f, title.y - 23.f + 96.f - 10.f};
    h.pointer(ui::PointerEvent::Type::Down, corner);
    for (int i = 1; i <= 8; ++i) {
        h.t += 16;
        h.pointer(ui::PointerEvent::Type::Move, {corner.x - 8.f * static_cast<float>(i), corner.y + 10.f * static_cast<float>(i)});
        h.frame();
    }
    h.pointer(ui::PointerEvent::Type::Up, {corner.x - 64.f, corner.y + 80.f});
    h.frame();
    REQUIRE(h.doc.find(note)->size.has_value());
    CHECK(h.doc.find(note)->size->w < 264.f);
    CHECK(h.doc.find(note)->size->h > 96.f);
}

TEST(app_canvas_note_dropped_on_a_list_row_goes_into_that_task) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
    auto task = h.doc.create(list, ObjectKind::Task, "Wiersz").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "Z zewnątrz").value();
    h.frame();
    const ui::Vec2 from = h.where("Z zewnątrz");
    const ui::Vec2 to = h.where("Wiersz");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, {to.x + 30.f, to.y});
    CHECK(h.doc.find(note)->parent == task);
}

TEST(app_canvas_drop_on_an_element_that_cannot_hold_it_changes_nothing) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Tylko zadania").value();
    auto note = h.doc.create(h.home, ObjectKind::Note, "Notka").value();
    h.frame();
    const core::Position listPos = *h.doc.find(list)->position;
    const ui::Vec2 from = h.where("Notka");
    const ui::Vec2 to = h.where("Tylko zadania");  // the list's header
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, {from.x + 60.f, from.y}, {to.x + 60.f, to.y});  // away from the auto-panning edge
    CHECK(h.doc.find(note)->parent == h.home);
    CHECK(*h.doc.find(list)->position == listPos);  // nothing was pushed away
}

TEST(app_canvas_map_dropped_anywhere_on_another_map_becomes_its_thought) {
    Harness h;
    auto a = h.doc.create(h.home, ObjectKind::MindMap, "Mapa A").value();
    (void)h.doc.create(a, ObjectKind::MindNode, "gałąź");
    auto b = h.doc.create(h.home, ObjectKind::MindMap, "Mapa B").value();
    h.frame();
    const ui::Vec2 from = h.where("Mapa B");
    const ui::Vec2 to = h.where("Mapa A");  // its title under the branches, not the centre
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, to);
    CHECK(h.doc.find(b)->parent == a);
    CHECK(h.doc.find(b)->kind == ObjectKind::MindNode);
}

TEST(app_canvas_task_card_dropped_on_a_calendar_header_is_scheduled_today) {
    Harness h;
    auto cal = h.doc.create(h.home, ObjectKind::Calendar, "Plan").value();
    auto task = h.doc.create(h.home, ObjectKind::Task, "Karta").value();
    h.frame();
    const ui::Vec2 from = h.where("Karta");
    const ui::Vec2 to = h.where("Plan");
    REQUIRE(from.y > 0 && to.y > 0);
    longPressDrag(h, from, to);
    const core::Object* t = h.doc.find(task);
    CHECK(t->parent == cal);
    REQUIRE(t->schedule.has_value());
    CHECK(core::startOfLocalDay(t->schedule->startMs) == core::startOfLocalDay(h.doc.now()));
}

TEST(app_note_title_shrinks_with_a_narrower_note) {
    Harness h;
    auto note = h.doc.create(h.home, ObjectKind::Note, "Mała").value();
    h.frame();
    CHECK(h.renderer.textScale.at("Mała") == 1.f);
    REQUIRE(h.doc.setSize(note, core::Size{132.f, 120.f}).ok());
    h.frame();
    CHECK(std::fabs(h.renderer.textScale.at("Mała") - 0.5f) < 0.01f);
}

TEST(app_dragged_widget_is_see_through) {
    Harness h;
    (void)h.doc.create(h.home, ObjectKind::Note, "Szyba");
    h.frame();
    const ui::Vec2 title = h.where("Szyba");
    CHECK(h.renderer.textAlpha.at("Szyba") == 255);
    h.pointer(ui::PointerEvent::Type::Down, title);
    h.t += 500;
    h.frame();
    h.t += 16;
    h.pointer(ui::PointerEvent::Type::Move, title + ui::Vec2{0.f, 30.f});
    h.frame();
    CHECK(h.renderer.textAlpha.at("Szyba") < 180);  // what is under it shows through
    h.pointer(ui::PointerEvent::Type::Up, title + ui::Vec2{0.f, 30.f});
    h.frame();
    CHECK(h.renderer.textAlpha.at("Szyba") == 255);
}

TEST(app_note_title_is_larger_than_its_text) {
    Harness h;
    auto note = h.doc.create(h.home, ObjectKind::Note, "Tytuł").value();
    REQUIRE(h.doc.setBody(note, "ab").ok());  // short: would fill the width at a huge size
    h.frame();
    const float title = h.renderer.textScale.at("Tytuł");
    const float text = h.renderer.textScale.at("ab");
    CHECK(title == 1.f);
    CHECK(title / text > 1.25f && title / text < 1.4f);  // ~30% (text scale in 1/8 steps)
}

namespace {
class FakeCalendar final : public ui::DeviceCalendarService {
public:
    std::vector<ui::DeviceEvent> list;
    int calls = 0;
    std::vector<ui::DeviceEvent> events(std::int64_t from, std::int64_t to) override {
        ++calls;
        std::vector<ui::DeviceEvent> out;
        for (const auto& e : list)
            if (e.startMs < to && e.endMs > from) out.push_back(e);
        return out;
    }
};

core::ObjectId datedTask(core::Document& doc, const core::ObjectId& cal, const char* title, core::TimeMs start) {
    auto t = doc.create(cal, ObjectKind::Task, title).value();
    (void)doc.setSchedule(t, core::Schedule{start, start + core::kHourMs, false});
    return t;
}
}  // namespace

TEST(app_agenda_widget_lists_upcoming_deadlines) {
    Harness h;
    auto cal = h.doc.create(h.home, ObjectKind::Calendar, "K").value();
    const core::TimeMs now = h.doc.now();
    (void)datedTask(h.doc, cal, "Za dwa dni", now + 2 * core::kDayMs);
    (void)datedTask(h.doc, cal, "Jutro rano", now + core::kDayMs);
    auto old = datedTask(h.doc, cal, "Dawno zrobione", now - 2 * core::kDayMs);
    (void)h.doc.setDone(old, true);
    (void)h.doc.create(h.home, ObjectKind::Agenda, "Terminy");
    h.frame();
    const ui::Vec2 a = h.where("Jutro rano"), b = h.where("Za dwa dni");
    REQUIRE(a.y > 0);
    REQUIRE(b.y > 0);
    CHECK(a.y < b.y);  // chronologically
    CHECK(h.where("Dawno zrobione").y < 0);  // done and past: gone
    h.tap(a);
    CHECK(h.doc.find(h.app.currentId())->title == "Jutro rano");
}

namespace {
// The app on the timeline, with the document's clock fixed at 8:00 today.
struct TimelineHarness {
    core::TimeMs now = core::startOfLocalDay(core::systemNowMs()) + 8 * core::kHourMs;
    core::Document doc{"local", [this] { return now; }};
    FakeTextInput input;
    FakeRenderer renderer;
    FakeCalendar phone;
    std::unique_ptr<app::App> app;
    ui::TimeMs t = 1000;

    explicit TimelineHarness(float height = 900.f) {
        app = std::make_unique<app::App>(doc, input, &phone);
        app->setViewport(400.f, height, {});
    }
    core::TimeMs today() const { return core::startOfLocalDay(now); }
    app::TimelineScreen& screen() { return dynamic_cast<app::TimelineScreen&>(app->currentScreen()); }
    void frame() {
        app->update(t);
        app->render(renderer);
    }
    void settle() {  // lets animations finish
        for (int i = 0; i < 80; ++i) {
            t += 50;
            frame();
        }
    }
    void tap(ui::Vec2 p) {
        app->onPointer({ui::PointerEvent::Type::Down, 1, p, t});
        t += 60;
        app->onPointer({ui::PointerEvent::Type::Up, 1, p, t});
        t += 16;
        frame();
    }
    // A slow vertical pull of `dy` dp (positive: the finger moves down), at `x`.
    void pull(float dy, float x = 200.f) {
        ui::Vec2 p{x, dy > 0 ? 200.f : 800.f};
        app->onPointer({ui::PointerEvent::Type::Down, 1, p, t});
        const int steps = static_cast<int>(std::fabs(dy) / 10.f);
        for (int i = 0; i < steps; ++i) {
            t += 16;
            p.y += dy > 0 ? 10.f : -10.f;
            app->onPointer({ui::PointerEvent::Type::Move, 1, p, t});
        }
        t += 200;  // held still before letting go: no flick
        app->onPointer({ui::PointerEvent::Type::Move, 1, p, t});
        app->onPointer({ui::PointerEvent::Type::Up, 1, p, t});
        settle();
    }
    ui::Vec2 where(const std::string& text) const {
        auto it = renderer.textPos.find(text);
        return it == renderer.textPos.end() ? ui::Vec2{-1, -1} : ui::Vec2{it->second.x + 4.f, it->second.y + 10.f};
    }
    // A slow sideways swipe of `dx` dp (negative: to the left: today's canvas comes in).
    void swipe(float dx) {
        ui::Vec2 p{dx < 0 ? 380.f : 40.f, 450.f};
        app->onPointer({ui::PointerEvent::Type::Down, 1, p, t});
        for (int i = 0; i < static_cast<int>(std::fabs(dx) / 10.f); ++i) {
            t += 16;
            p.x += dx < 0 ? -10.f : 10.f;
            app->onPointer({ui::PointerEvent::Type::Move, 1, p, t});
            frame();
        }
        t += 200;
        app->onPointer({ui::PointerEvent::Type::Move, 1, p, t});
        app->onPointer({ui::PointerEvent::Type::Up, 1, p, t});
        settle();
    }
    void openCanvas() {
        swipe(-250.f);
        frame();
    }
};
}  // namespace

TEST(app_uses_the_screen_around_a_camera_island) {
    Harness h;
    ui::Insets safe;
    safe.island = {185.f, 10.f, 30.f, 30.f};  // the top inset is 0: the strip beside it is used
    CHECK(safe.clearTop() > safe.island.bottom());
    CHECK(safe.clearRight(0.f, 56.f, 380.f) < safe.island.x);
    CHECK(safe.clearRight(60.f, 90.f, 380.f) == 380.f);  // below it: the whole width
    h.app.setViewport(400.f, 800.f, safe);
    REQUIRE(h.doc.setTitle(h.home, "Bardzo długi tytuł zadania, który nie zmieści się obok kamerki").ok());
    h.frame();
    // The bar's title stops before the island.
    bool found = false;
    for (const auto& [text, pos] : h.renderer.textPos) {
        if (text.rfind("Bardzo", 0) != 0 && text.find("…") == std::string::npos) continue;
        if (pos.y > 56.f) continue;
        found = true;
        CHECK(pos.x + h.renderer.measureText(text, ui::TextStyle::BodyBold).x <= safe.island.x);
    }
    CHECK(found);
}

TEST(app_starts_on_the_timeline_and_the_former_general_task_joins_it) {
    // A document from before 0.7: the root was the general task, with content.
    core::TimeMs now = core::startOfLocalDay(core::systemNowMs()) + 8 * core::kHourMs;
    core::Document doc{"local", [&now] { return now; }};
    auto list = doc.create(kRootId, ObjectKind::TaskList, "Zakupy").value();
    REQUIRE(doc.setTitle(kRootId, "Zadanie ogólne").ok());
    FakeTextInput input;
    FakeRenderer renderer;
    app::App app{doc, input};
    app.setViewport(400.f, 900.f, {});
    app.update(1000);
    app.render(renderer);
    REQUIRE(doc.timeline());
    CHECK(app.currentId() == doc.timeline()->id);
    // Now an ordinary task on the timeline, without a deadline, from today on.
    const core::Object* task = doc.find(doc.find(list)->parent);
    REQUIRE(task);
    CHECK(task->title == "Zadanie ogólne");
    CHECK(task->parent == doc.timeline()->id);
    CHECK(task->anchorMs == now);
    CHECK((doc.root().children == std::vector<core::ObjectId>{doc.timeline()->id}));
    CHECK(renderer.textPos.count("8:00"));                // the time of now, by the axis
    auto& line = dynamic_cast<app::TimelineScreen&>(app.currentScreen());
    // Not on the axis: on today's canvas, lying beside it.
    CHECK(!renderer.textPos.count("Zadanie ogólne") || renderer.textPos.at("Zadanie ogólne").x > line.sheetLeft());
    line.unfold();
    for (ui::TimeMs t = 1100; t < 3000; t += 50) {
        app.update(t);
        app.render(renderer);
    }
    REQUIRE(renderer.textPos.count("Zadanie ogólne"));  // moving with the present, on today's canvas
    const ui::Vec2 p = renderer.textPos.at("Zadanie ogólne") + ui::Vec2{2.f, 3.f};
    app.onPointer({ui::PointerEvent::Type::Down, 1, p, 3100});
    app.onPointer({ui::PointerEvent::Type::Up, 1, p, 3160});
    app.update(3200);
    CHECK(app.currentId() == task->id);
    CHECK(app.back());
    CHECK(app.back());   // puts today's canvas away
    CHECK(!app.back());  // the timeline is the start: Back leaves the app
    // Once only.
    app::App again{doc, input};
    CHECK(doc.find(list)->parent == task->id);
    CHECK(doc.children(doc.timeline()->id).size() == 1);
}

TEST(app_timeline_shows_events_flags_and_tasks) {
    TimelineHarness h;
    const core::TimeMs today = h.today();
    h.phone.list.push_back({"Z telefonu", "Google", today + 13 * core::kHourMs, today + 14 * core::kHourMs, false, {}});
    h.phone.list.push_back({"Urlop", "Google", today, core::nextMidnight(today), true, {}});
    auto ev = h.doc.create(h.doc.timeline()->id, ObjectKind::Event, "Długie").value();
    (void)h.doc.setSchedule(ev, core::Schedule{today + 9 * core::kHourMs, today + 11 * core::kHourMs, false});
    auto project = h.doc.create(h.doc.timeline()->id, ObjectKind::Task, "Projekt").value();
    auto cal = h.doc.create(project, ObjectKind::Calendar, "K").value();
    (void)datedTask(h.doc, cal, "Oddać raport", today + 10 * core::kHourMs);
    auto allDay = h.doc.create(cal, ObjectKind::Task, "Bez godziny").value();
    (void)h.doc.setSchedule(allDay, core::Schedule{today, today, true});
    h.frame();
    // Every event: a narrow capsule with its flag (time above the line, name and length below).
    REQUIRE(h.renderer.textPos.count("Długie"));
    REQUIRE(h.renderer.textPos.count("9:00"));
    CHECK(h.renderer.textPos.count("2 h"));
    CHECK(h.renderer.textPos.at("Długie").y > h.renderer.textPos.at("9:00").y);
    // One hour: too short, so a flag (time above the line, name and length below).
    CHECK(h.renderer.textPos.count("Z telefonu"));
    CHECK(h.renderer.textPos.count("13:00"));
    CHECK(h.renderer.textPos.count("1 h"));
    CHECK(h.renderer.textPos.at("Z telefonu").y > h.renderer.textPos.at("13:00").y);
    CHECK(h.renderer.textPos.count("Urlop"));  // all-day: a bar under the day's name
    // A deadline hour: on the axis's right side at 10:00; no hour: with the present.
    REQUIRE(h.renderer.textPos.count("Oddać raport"));
    CHECK(h.renderer.textPos.at("Oddać raport").x > h.renderer.textPos.at("Długie").x);
    CHECK(h.renderer.textPos.at("Oddać raport").y > h.renderer.textPos.at("9:00").y);
    CHECK(h.renderer.textPos.count("Bez godziny"));
    CHECK(h.phone.calls > 0);
    // Past its hour and undone: off the axis, overdue, on today's canvas.
    h.now = today + 12 * core::kHourMs;
    h.frame();
    CHECK(!h.renderer.textPos.count("Oddać raport") || h.renderer.textPos.at("Oddać raport").x > h.screen().sheetLeft());
    h.openCanvas();
    const auto overdue = std::find_if(h.renderer.textPos.begin(), h.renderer.textPos.end(),
                                      [](const auto& kv) { return kv.first.rfind("zaległe", 0) == 0; });
    CHECK(overdue != h.renderer.textPos.end());
}

TEST(app_timeline_leaves_the_present_only_for_a_firm_pull_and_days_pass_freely) {
    TimelineHarness h;
    h.frame();
    const core::TimeMs day = h.screen().shownDay();
    CHECK(h.screen().inPresent());
    // A little past the present's edge springs back.
    h.pull(120.f);
    CHECK(h.screen().inPresent());
    CHECK(h.screen().shownDay() == day);
    // Firmly: out into the past, and from there on days pass without resistance.
    h.pull(400.f);
    CHECK(!h.screen().inPresent());
    h.pull(700.f);
    h.pull(700.f);
    CHECK(h.screen().shownDay() < core::timelineDayStart(day - 1, 4));  // two days back
    // Away from the next 24 hours: the round button at the bottom brings the present back.
    h.tap({200.f, 900.f - 16.f - 24.f});
    h.settle();
    CHECK(h.screen().inPresent());
    CHECK(h.screen().shownDay() == day);
    CHECK(h.screen().topTime() <= h.now);
}

TEST(app_timeline_jumps_to_a_day_from_the_month) {
    TimelineHarness h;
    h.frame();
    REQUIRE(h.where("Przejdź do dnia").y < 0);
    h.tap({30.f, 24.f});  // the date at the top
    REQUIRE(h.renderer.textPos.count("Przejdź do dnia"));
    // The 25th of this month (its number in the grid; no hour on the axis reads 25).
    const core::LocalDate d = core::localDate(h.now);
    REQUIRE(h.renderer.textPos.count("25"));
    h.tap(h.where("25"));
    h.settle();
    if (d.day != 25) CHECK(!h.screen().inPresent());
    CHECK(h.screen().shownDay() == core::localTime(d.year, d.month, 25, 4));
}

TEST(app_timeline_adds_tasks_in_the_present_and_later_but_not_in_the_past) {
    TimelineHarness h;
    h.frame();
    const core::ObjectId timeline = h.doc.timeline()->id;
    // Right of the axis, at 11:00 today (the view starts at 6:30): from now on.
    h.tap({h.screen().sheetLeft() - 6.f, 4.5f * app::TimelineScreen::kHourH * h.screen().zoom()});
    REQUIRE(h.where("Zadanie").y > 0);
    h.tap(h.where("Zadanie"));
    h.app->onText({"Pranie"});
    h.app->onKey({ui::Key::Enter});
    h.frame();
    auto kids = h.doc.children(timeline);
    REQUIRE(kids.size() == 1);
    CHECK(kids[0]->title == "Pranie");
    CHECK(kids[0]->anchorMs == h.now);
    CHECK(core::timelinePlace(h.doc, *kids[0], h.now).mode == core::TimelinePlace::Mode::Following);
    // At about 7:45 (under the header's buttons), already past: nothing.
    h.tap({h.screen().sheetLeft() - 6.f, 1.25f * app::TimelineScreen::kHourH * h.screen().zoom()});
    CHECK(h.where("Notatka").y < 0);
    CHECK(h.doc.children(timeline).size() == 1);
    // The next day: it waits there, then moves with the present from that day on.
    h.pull(-1600.f);
    REQUIRE(h.screen().shownDay() == h.today() + core::kDayMs + 4 * core::kHourMs);
    h.tap({h.screen().sheetLeft() - 6.f, 400.f});
    REQUIRE(h.where("Notatka").y > 0);
    h.tap(h.where("Notatka"));
    h.app->onText({"Kupić bilety"});
    h.app->onKey({ui::Key::Enter});
    h.frame();
    kids = h.doc.children(timeline);
    REQUIRE(kids.size() == 2);
    CHECK(kids[1]->kind == ObjectKind::Note);
    CHECK(kids[1]->anchorMs > h.today() + core::kDayMs);
    CHECK(core::timelinePlace(h.doc, *kids[1], h.now).mode == core::TimelinePlace::Mode::Waiting);
}

TEST(app_timeline_note_is_ticked_off_like_a_task) {
    TimelineHarness h;
    auto note = h.doc.create(h.doc.ensureTimeline().value(), ObjectKind::Note, "Podlać kwiaty").value();
    h.frame();
    h.openCanvas();
    REQUIRE(h.renderer.textPos.count("Podlać kwiaty"));
    // Drawn as on a canvas (its title in the header, 14 dp in), with a checkbox on its top-left corner.
    const float z = h.screen().canvasZoom();
    const ui::Vec2 title = h.renderer.textPos.at("Podlać kwiaty");
    h.tap({title.x - 14.f * z, title.y - 13.f * z});
    CHECK(h.doc.find(note)->done);
    CHECK(h.doc.find(note)->doneMs == h.now);
    h.now += 2 * core::kHourMs;  // it stays where it was ticked off
    CHECK(core::timelinePlace(h.doc, *h.doc.find(note), h.now).at == h.now - 2 * core::kHourMs);
}

TEST(app_timeline_shows_elements_as_on_a_canvas_and_zooms) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto list = h.doc.create(tl, ObjectKind::TaskList, "Zakupy").value();
    auto milk = h.doc.create(list, ObjectKind::Task, "Mleko").value();
    h.frame();
    const float z = h.screen().zoom();
    CHECK(z < 1.f);  // zoomed out so the widgets fit the width
    h.openCanvas();
    // The list widget with its rows, on today's canvas; ticking a row works as on a canvas.
    REQUIRE(h.renderer.textPos.count("Zakupy"));
    REQUIRE(h.renderer.textPos.count("Mleko"));
    const float cz = h.screen().canvasZoom();
    const ui::Vec2 row = h.renderer.textPos.at("Mleko");
    h.tap({row.x - 20.f * cz, row.y + 10.f * cz});  // the row's checkbox
    CHECK(h.doc.find(milk)->done);
    CHECK(!h.doc.find(list)->done);
    // Put down again: Ctrl + wheel zooms the timeline around the pointer.
    CHECK(h.app->back());
    h.settle();
    h.app->onScroll({{300.f, 400.f}, 1.f, true});
    h.frame();
    CHECK(h.screen().zoom() > z);
}

TEST(app_timeline_element_dropped_on_the_top_bar_is_deleted) {
    TimelineHarness h;
    auto note = h.doc.create(h.doc.ensureTimeline().value(), ObjectKind::Note, "Do kosza").value();
    h.frame();
    h.openCanvas();
    REQUIRE(h.renderer.textPos.count("Do kosza"));
    const ui::Vec2 from = h.renderer.textPos.at("Do kosza") + ui::Vec2{3.f, 3.f};
    h.app->onPointer({ui::PointerEvent::Type::Down, 1, from, h.t});
    h.t += 500;
    h.frame();
    for (int i = 1; i <= 10; ++i) {
        h.t += 16;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, {from.x + 10.f * i, from.y + (20.f - from.y) * i / 10.f}, h.t});
        h.frame();
    }
    h.app->onPointer({ui::PointerEvent::Type::Up, 1, {from.x + 100.f, 20.f}, h.t});  // the bar, past its corner square
    h.frame();
    CHECK(h.doc.find(note) == nullptr);
}

TEST(app_timeline_pulled_left_opens_the_deadlines) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto project = h.doc.create(tl, ObjectKind::Task, "Projekt").value();
    auto cal = h.doc.create(project, ObjectKind::Calendar, "K").value();
    (void)datedTask(h.doc, cal, "Oddać raport", h.today() + 15 * core::kHourMs);
    h.frame();
    // Moves of (10, slope * 10) dp; after `straysAt` of them it heads straight down for a while.
    const auto swipe = [&](float dx, float slope = 0.f, int straysAt = -1) {
        ui::Vec2 p{40.f, 300.f};
        h.app->onPointer({ui::PointerEvent::Type::Down, 1, p, h.t});
        for (int i = 0; i < static_cast<int>(dx / 10.f); ++i) {
            h.t += 16;
            if (i == straysAt) {
                for (int k = 0; k < 5; ++k) {
                    h.t += 16;
                    p.y += 10.f;
                    h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
                }
            }
            p.x += 10.f;
            p.y += slope * 10.f;
            h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
            h.frame();
        }
        h.t += 200;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
        h.app->onPointer({ui::PointerEvent::Type::Up, 1, p, h.t});
        h.settle();
    };
    swipe(100.f);  // a little: springs back
    CHECK(!h.app->canGoBack());
    // Far, but straying off the pull past the edge: blocked until the finger is lifted.
    swipe(350.f, 0.f, 20);
    CHECK(!h.app->canGoBack());
    // Far and slanting (within 45 degrees), the view moving both ways: opens.
    swipe(350.f, 0.5f);
    REQUIRE(h.app->canGoBack());
    CHECK(h.app->back());
    CHECK(h.renderer.textPos.count("Oddać raport"));
    swipe(350.f);  // past the axis and its events: the deadlines
    REQUIRE(h.app->canGoBack());
    CHECK(h.renderer.textPos.count("Terminy"));
    CHECK(h.renderer.textPos.count("Oddać raport"));
    CHECK(h.renderer.textPos.count("15:00"));
    CHECK(h.app->back());
    CHECK(h.app->currentId() == tl);
}

TEST(app_details_delete_button_asks_first) {
    Harness h;
    auto note = h.doc.create(h.home, ObjectKind::Note, "Do usunięcia").value();
    h.app.openDetails(note);
    h.frame();
    REQUIRE(h.where("Usuń").y > 0);
    h.tap(h.where("Usuń"));
    CHECK(h.doc.find(note) != nullptr);  // only asked
    CHECK(h.renderer.textPos.count("Usunąć „Do usunięcia”?"));
    // The sheet's first row ("Usuń"): 56 dp under its top, which is 176 dp above the bottom.
    h.tap({100.f, 800.f - 176.f + 56.f + 23.f});
    CHECK(h.doc.find(note) == nullptr);
    CHECK(h.app.currentId() == h.home);  // the page of what is gone closes
}

TEST(app_description_text_is_edited_in_place) {
    Harness h;
    const ui::Vec2 title = h.where("Dom");
    REQUIRE(title.y > 0);
    h.tap(title);
    REQUIRE(h.input.active);
    CHECK(h.where("Gotowe").y > 0);  // in place: no card with "Zapisz"
    CHECK(h.where("Zapisz").y < 0);
    h.app.onText({" i ogród"});
    h.frame();
    h.tap(h.where("Gotowe"));
    CHECK(h.doc.find(h.home)->title == "Dom i ogród");
    CHECK(!h.input.active);
}

TEST(app_today_is_a_canvas_where_undated_elements_stand_anywhere) {
    TimelineHarness h;
    h.frame();
    const float z = h.screen().zoom();
    // Far below now, still today: the element stands right there and moves with the present.
    const float y = (1.5f * app::TimelineScreen::kHourH + 400.f) * z;
    h.tap({h.screen().sheetLeft() - 6.f, y});
    REQUIRE(h.where("Notatka").y > 0);
    h.tap(h.where("Notatka"));
    h.app->onText({"Tu i teraz"});
    h.app->onKey({ui::Key::Enter});
    h.frame();
    const auto kids = h.doc.children(h.doc.timeline()->id);
    REQUIRE(kids.size() == 1);
    REQUIRE(kids[0]->position.has_value());
    CHECK(kids[0]->position->y > 300.f);  // its place below now on today's canvas
    CHECK(kids[0]->anchorMs == h.now);
    REQUIRE(h.renderer.textPos.count("Tu i teraz"));
    const float before = h.renderer.textPos.at("Tu i teraz").y;
    h.now += core::kHourMs;  // an hour later it is in the same place on the screen
    h.frame();
    CHECK(std::fabs(h.renderer.textPos.at("Tu i teraz").y - before) < 1.f);
}

TEST(app_timetable_is_made_on_its_axis_and_repeats_on_the_timeline) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto tt = h.doc.create(tl, ObjectKind::Timetable, "Szkoła").value();
    REQUIRE(h.doc.setAnchor(tt, h.today()).ok());
    h.app->navigateTo(tt);
    h.frame();
    REQUIRE(h.renderer.textPos.count("Szkoła · 7 dni"));
    // Day 1 starts 16 dp under the top bar; its 0:00 is 44 dp lower. The left side at 10:00: an event.
    const float day0 = 56.f + 16.f + 44.f;
    h.tap({60.f, day0 + 10.f * app::TimetableScreen::kHourH + 5.f});
    h.frame();
    // A new event opens its whole details page, the name being typed in place.
    REQUIRE(h.input.active);
    CHECK(h.renderer.textPos.count("Zmień czas"));
    h.app->onText({"Matematyka"});
    h.app->onKey({ui::Key::Enter});
    h.frame();
    h.app->back();  // back to the timetable
    h.frame();
    auto kids = h.doc.children(tt);
    REQUIRE(kids.size() == 1);
    CHECK(kids[0]->kind == ObjectKind::Event);
    CHECK(kids[0]->title == "Matematyka");
    CHECK(kids[0]->schedule->startMs == 10 * core::kHourMs);
    // The right side at 11:00: a task.
    h.tap({330.f, day0 + 11.f * app::TimetableScreen::kHourH + 5.f});
    h.app->onText({"Zeszyt"});
    h.app->onKey({ui::Key::Enter});
    h.frame();
    kids = h.doc.children(tt);
    REQUIRE(kids.size() == 2);
    CHECK(kids[1]->kind == ObjectKind::Task);
    // Switched on: on the timeline today, the task's occurrence ticked off on its own.
    REQUIRE(h.doc.setSelection(tl, {tt}).ok());
    h.app->back();
    h.frame();
    CHECK(h.renderer.textPos.count("Matematyka"));
    REQUIRE(h.renderer.textPos.count("Zeszyt"));
    const float z = h.screen().zoom();
    const ui::Vec2 task = h.renderer.textPos.at("Zeszyt");
    const float k = app::TimelineScreen::kDatedScale;
    h.tap({task.x - 40.f * k * z, task.y + 13.f * k * z});  // its checkbox
    REQUIRE(h.doc.find(kids[1]->id)->doneOccurrences.size() == 1);
    CHECK(h.doc.find(kids[1]->id)->doneOccurrences[0] == h.today() + 11 * core::kHourMs);
    CHECK(!h.doc.find(kids[1]->id)->done);
}

TEST(app_event_time_has_an_end) {
    TimelineHarness h;
    auto ev = h.doc.create(h.doc.ensureTimeline().value(), ObjectKind::Event, "Spotkanie").value();
    REQUIRE(h.doc.setSchedule(ev, core::Schedule{h.today() + 10 * core::kHourMs, h.today() + 11 * core::kHourMs, false}).ok());
    h.app->setDeadline(ev);
    h.frame();
    REQUIRE(h.renderer.textPos.count("10:00"));
    REQUIRE(h.renderer.textPos.count("11:00"));  // the end, under the start
    CHECK(h.renderer.textPos.at("11:00").y > h.renderer.textPos.at("10:00").y);
    // Its "+" (the second row's): 15 minutes longer.
    const ui::Vec2 end = h.renderer.textPos.at("11:00");
    h.tap({end.x + 32.f + 40.f + 20.f - 8.f, end.y + 10.f});
    CHECK(h.renderer.textPos.count("11:15"));
    h.tap(h.where("Zapisz"));
    CHECK(h.doc.find(ev)->schedule->endMs == h.today() + 11 * core::kHourMs + 15 * core::kMinuteMs);
    CHECK(h.doc.find(ev)->schedule->startMs == h.today() + 10 * core::kHourMs);
}

TEST(app_ticking_off_with_undone_tasks_inside_asks_first) {
    Harness h;
    auto big = h.doc.create(h.home, ObjectKind::Task, "Przeprowadzka").value();
    auto list = h.doc.create(big, ObjectKind::TaskList, "Do zrobienia").value();
    auto a = h.doc.create(list, ObjectKind::Task, "Spakować").value();
    (void)h.doc.create(list, ObjectKind::Task, "Wynająć auto");
    h.app.toggleDone(big);
    h.frame();
    CHECK(!h.doc.find(big)->done);  // asked first
    REQUIRE(h.renderer.textPos.count("„Przeprowadzka” ma niezrobione zadania"));
    REQUIRE(h.renderer.textPos.count("Spakować"));
    const ui::Vec2 row = h.where("Spakować");
    h.tap({row.x - 25.f, row.y});  // its checkbox, right in the sheet
    CHECK(h.doc.find(a)->done);
    CHECK(!h.doc.find(big)->done);
    h.tap(h.where("Zignoruj zadania"));
    CHECK(h.doc.find(big)->done);
    // Nothing undone inside: no question.
    auto small = h.doc.create(h.home, ObjectKind::Task, "Drobiazg").value();
    h.app.toggleDone(small);
    CHECK(h.doc.find(small)->done);
}

TEST(app_new_tasks_on_a_list_come_first) {
    Harness h;
    auto list = h.doc.create(h.home, ObjectKind::TaskList, "Lista").value();
    auto old = h.doc.create(list, ObjectKind::Task, "Stare").value();
    h.app.createAndName(list, ObjectKind::Task);
    h.app.onText({"Nowe"});
    h.app.onKey({ui::Key::Enter});
    h.frame();
    const auto kids = h.doc.children(list);
    REQUIRE(kids.size() == 2);
    CHECK(kids[0]->title == "Nowe");
    CHECK(kids[1]->id == old);
}

TEST(app_timeline_shows_all_day_events_under_the_date_and_above_the_folded_axis) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto bal = h.doc.create(tl, ObjectKind::Event, "Bal").value();
    REQUIRE(h.doc.setSchedule(bal, core::Schedule{h.today(), h.today(), true}).ok());
    h.frame();
    // Under the date in the top-left corner.
    const auto date = std::find_if(h.renderer.textPos.begin(), h.renderer.textPos.end(),
                                   [](const auto& kv) { return kv.first.find(".") != std::string::npos && kv.second.y < 40.f; });
    REQUIRE(date != h.renderer.textPos.end());
    REQUIRE(h.renderer.textPos.count("Bal"));
    CHECK(h.renderer.textPos.at("Bal").y > date->second.y + 20.f);
    CHECK(h.renderer.textPos.at("Bal").x < date->second.x + 10.f);
    // Over the folded axis: smaller, no wider than it.
    h.openCanvas();
    REQUIRE(h.screen().unfolded());
    REQUIRE(h.renderer.textPos.count("Bal"));
    CHECK(h.renderer.textPos.at("Bal").x < app::TimelineScreen::kFoldedW);
    CHECK(h.renderer.textScale.at("Bal") < 1.f);
    CHECK(h.renderer.textPos.at("Bal").x + h.renderer.textScale.at("Bal") * 24.f <= app::TimelineScreen::kFoldedW);
}

TEST(app_todays_canvas_comes_in_only_when_dragged_by_it_within_45_degrees) {
    TimelineHarness h;
    h.doc.create(h.doc.ensureTimeline().value(), ObjectKind::Note, "Kartka").value();
    h.frame();
    const auto drag = [&h](ui::Vec2 p, ui::Vec2 step, int n) {
        h.app->onPointer({ui::PointerEvent::Type::Down, 1, p, h.t});
        for (int i = 0; i < n; ++i) {
            h.t += 16;
            p = p + step;
            h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
            h.frame();
        }
        h.t += 200;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
        h.app->onPointer({ui::PointerEvent::Type::Up, 1, p, h.t});
        h.settle();
    };
    // Begun beside it (left of its edge): the view moves, the canvas stays.
    drag({h.screen().sheetLeft() - 20.f, 450.f}, {-10.f, 0.f}, 25);
    CHECK(!h.screen().unfolded());
    // Begun on it, to the left: it comes in.
    drag({380.f, 450.f}, {-10.f, 0.f}, 8);
    CHECK(h.screen().unfolded());
    CHECK(h.app->back());
    h.settle();
    REQUIRE(!h.screen().unfolded());
    // On it, but straying more than 45 degrees from the left: blocked until let go.
    h.app->onPointer({ui::PointerEvent::Type::Down, 1, {380.f, 450.f}, h.t});
    ui::Vec2 p{380.f, 450.f};
    for (int i = 0; i < 4; ++i) {  // left at first ...
        h.t += 16;
        p.x -= 10.f;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
        h.frame();
    }
    for (int i = 0; i < 3; ++i) {  // ... then down ...
        h.t += 16;
        p.y += 15.f;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
        h.frame();
    }
    for (int i = 0; i < 20; ++i) {  // ... and left again, far
        h.t += 16;
        p.x -= 10.f;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, p, h.t});
        h.frame();
    }
    h.t += 200;
    h.app->onPointer({ui::PointerEvent::Type::Up, 1, p, h.t});
    h.settle();
    CHECK(!h.screen().unfolded());
}

TEST(app_todays_canvas_slides_out_bounded_and_folds_into_the_future) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto note = h.doc.create(tl, ObjectKind::Note, "Na kanwie").value();
    REQUIRE(h.doc.setPosition(note, {100.f, 200.f}).ok());
    h.frame();
    CHECK(!h.renderer.textPos.count("Na kanwie") || h.renderer.textPos.at("Na kanwie").x > h.screen().sheetLeft());  // beside the axis
    h.swipe(-30.f);  // a little: back
    CHECK(!h.screen().unfolded());
    h.openCanvas();  // a swipe to the left brings it in
    REQUIRE(h.screen().unfolded());
    REQUIRE(h.renderer.textPos.count("Na kanwie"));  // as a note on a canvas, with its corner checkbox
    // Moved anywhere inside its edges: nothing pushed, no touching rules; never outside them.
    const ui::Vec2 from = h.renderer.textPos.at("Na kanwie") + ui::Vec2{3.f, 3.f};
    h.app->onPointer({ui::PointerEvent::Type::Down, 1, from, h.t});
    h.t += 500;
    h.frame();
    for (int i = 1; i <= 10; ++i) {
        h.t += 16;
        h.app->onPointer({ui::PointerEvent::Type::Move, 1, {from.x + 3.f * i, from.y + 15.f * i}, h.t});
        h.frame();
    }
    h.app->onPointer({ui::PointerEvent::Type::Up, 1, {from.x + 30.f, from.y + 150.f}, h.t});
    h.frame();
    const core::Position p = *h.doc.find(note)->position;
    CHECK(p.y > 200.f);
    CHECK(p.x >= 0.f);
    CHECK(p.x <= app::TimelineScreen::kNowCanvasW);
    // Back puts it away; the axis stays on the present.
    CHECK(h.app->back());
    h.settle();
    CHECK(!h.screen().unfolded());
    CHECK(h.screen().inPresent());
    // In again, and a firm pull past its bottom edge: away, into the future.
    h.openCanvas();
    for (int k = 0; k < 6 && h.screen().unfolded(); ++k) h.pull(-700.f, 80.f);  // on it: down to its bottom and past it
    CHECK(!h.screen().unfolded());
    CHECK(!h.screen().inPresent());
    CHECK(h.screen().shownDay() == h.today() + core::kDayMs + 4 * core::kHourMs);
}

TEST(app_timetable_days_off_are_marked_on_a_month) {
    TimelineHarness h;
    const core::ObjectId tl = h.doc.ensureTimeline().value();
    auto tt = h.doc.create(tl, ObjectKind::Timetable, "Szkoła").value();
    REQUIRE(h.doc.setAnchor(tt, h.today()).ok());
    h.app->pickTimetablePause(tt);
    h.frame();
    REQUIRE(h.renderer.textPos.count("Odwołania: Szkoła"));
    // From the 25th to the 27th of this month (day numbers no hour label shares).
    REQUIRE(h.renderer.textPos.count("25"));
    h.tap(h.where("25"));
    h.tap(h.where("27"));
    const core::LocalDate d = core::localDate(h.now);
    REQUIRE(h.doc.find(tt)->pauses.size() == 1);
    CHECK(h.doc.find(tt)->pauses[0].first == core::localTime(d.year, d.month, 25));
    CHECK(h.doc.find(tt)->pauses[0].second == core::localTime(d.year, d.month, 28));
    // The same stretch again: back on.
    h.tap(h.where("25"));
    h.tap(h.where("27"));
    CHECK(h.doc.find(tt)->pauses.empty());
}

TEST(app_phone_events_only_on_the_days_they_cover) {
    core::Document doc;
    FakeTextInput input;
    struct Loose final : ui::DeviceCalendarService {  // returns everything, like a UTC-matched query
        std::vector<ui::DeviceEvent> list;
        std::vector<ui::DeviceEvent> events(std::int64_t, std::int64_t) override { return list; }
    } phone;
    const core::TimeMs today = core::startOfLocalDay(doc.now());
    const core::TimeMs tomorrow = core::nextMidnight(today);
    phone.list.push_back({"Urlop", "", today, tomorrow, true, {}});
    app::App app{doc, input, &phone};
    CHECK(app.deviceEvents(today, tomorrow).size() == 1);
    CHECK(app.deviceEvents(tomorrow, core::nextMidnight(tomorrow)).empty());
}
