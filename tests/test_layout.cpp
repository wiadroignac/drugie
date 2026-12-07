// Canvas rules (padding + every widget touches a neighbour, squeeze-in) and
// the fractal geometry of mind maps (bounded size, equal angles).

#include <cmath>
#include <random>

#include "TestFramework.hpp"
#include "drugie/app/CanvasLayout.hpp"
#include "drugie/app/FractalLayout.hpp"

using namespace drugie;
using app::canvas::Item;
using core::ObjectKind;
using ui::Rect;

namespace {

bool rulesHold(const std::vector<Item>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (app::canvas::colliding(items[i].rect, items[j].rect)) return false;
        }
        if (items.size() > 1 && !app::canvas::hasNeighbour(items, i)) return false;
    }
    return true;
}

bool allConnected(const std::vector<Item>& items) {
    for (bool c : app::canvas::connectedToRoot(items))
        if (!c) return false;
    return true;
}

}  // namespace

TEST(canvas_drop_snaps_next_to_a_neighbour) {
    std::vector<Item> items{{"a", {0, 0, 264, 200}}, {"b", {280, 0, 264, 200}}, {"c", {0, 0, 264, 100}}};
    app::canvas::drop(items, 2, {5, 400});  // far below "a"
    CHECK(items[2].rect.x == 0.f);         // aligned with "a"
    CHECK(items[2].rect.y == 216.f);       // exactly one padding below it
    CHECK(app::canvas::touching(items[0].rect, items[2].rect));
    CHECK(rulesHold(items));
}

TEST(canvas_drop_between_widgets_squeezes_in) {
    std::vector<Item> items{{"a", {0, 0, 264, 200}}, {"b", {280, 0, 264, 200}}, {"c", {0, 400, 264, 200}}};
    app::canvas::drop(items, 2, {150, 0});  // right between "a" and "b"
    CHECK(items[0].rect.x < items[2].rect.x);
    CHECK(items[2].rect.x < items[1].rect.x);  // "b" was pushed aside
    CHECK(items[2].rect.y == 0.f);
    CHECK(rulesHold(items));
}

TEST(canvas_drop_into_a_column_pushes_lower_widgets_down) {
    // Column: list, calendar, map; a tall note squeezed in under the list.
    std::vector<Item> items{{"list", {0, 0, 264, 134}},     {"cal", {0, 190, 264, 216}},
                            {"map", {0, 422, 264, 242}},    {"right", {280, 0, 264, 174}},
                            {"note", {280, 600, 264, 194}}};
    app::canvas::drop(items, 4, {0, 140});
    CHECK(items[4].rect.x == 0.f);
    for (std::size_t i = 0; i < 4; ++i) CHECK(items[i].rect.x == (i == 3 ? 280.f : 0.f));  // nothing pushed sideways
    CHECK(items[1].rect.y > items[4].rect.y);  // calendar now below the note
    CHECK(items[2].rect.y > items[1].rect.y);  // and the map below the calendar
    CHECK(rulesHold(items));
}

TEST(canvas_drop_onto_a_widget_in_a_column_pushes_it_down) {
    // A calendar from the right column dropped right onto the map under the list.
    std::vector<Item> items{{"list", {0, 0, 264, 254}},  {"map", {0, 270, 236, 252}},
                            {"right", {280, 0, 264, 174}}, {"cal", {280, 190, 264, 216}},
                            {"note", {280, 422, 264, 194}}};
    app::canvas::drop(items, 3, {2, 290});  // centres almost on top of each other
    CHECK(items[3].rect.x == 0.f);
    CHECK(items[1].rect.x == 0.f);                     // the map stays in its column...
    CHECK(items[1].rect.y >= items[3].rect.bottom());  // ...below the calendar
    CHECK(rulesHold(items));
}

TEST(canvas_normalize_reattaches_isolated_widgets) {
    std::vector<Item> items{{"a", {0, 0, 264, 200}}, {"b", {1000, 1000, 264, 120}}};
    app::canvas::normalize(items);
    CHECK(app::canvas::touching(items[0].rect, items[1].rect));
    // A widget that grew pushes the one below it down instead of overlapping.
    items = {{"a", {0, 0, 264, 200}}, {"b", {0, 216, 264, 100}}};
    items[0].rect.h = 300;
    app::canvas::normalize(items);
    CHECK(items[1].rect.y == 316.f);
    CHECK(rulesHold(items));
}

TEST(canvas_place_new_keeps_creation_order) {
    // New widgets fill the row (masonry), never go above the first one.
    const float heights[] = {290, 200, 260, 280, 190, 120};
    std::vector<Item> items;
    for (float h : heights) {
        const ui::Vec2 p = app::canvas::placeNew(items, {264.f, h}, 544.f);
        items.push_back({std::to_string(items.size()), {p.x, p.y, 264.f, h}});
    }
    CHECK(items[0].rect.x == 0.f && items[0].rect.y == 0.f);
    CHECK(items[1].rect.x == 280.f && items[1].rect.y == 0.f);  // next to the first one
    for (const Item& it : items) {
        CHECK(it.rect.x >= 0.f && it.rect.y >= 0.f);
        CHECK(it.rect.right() <= 544.f);
    }
    CHECK(items[2].rect.x == 280.f && items[2].rect.y == 216.f);  // under the shorter column
    CHECK(rulesHold(items));
}

TEST(canvas_rules_hold_after_many_random_drops) {
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> pos(-300.f, 900.f);
    std::uniform_real_distribution<float> height(96.f, 320.f);
    std::vector<Item> items;
    for (int i = 0; i < 7; ++i) {
        const ui::Vec2 size{264.f, height(rng)};
        const ui::Vec2 p = app::canvas::placeNew(items, size, 544.f);
        items.push_back({std::to_string(i), {p.x, p.y, size.x, size.y}});
        REQUIRE(rulesHold(items));
    }
    for (int step = 0; step < 300; ++step) {
        const std::size_t k = static_cast<std::size_t>(rng() % items.size());
        app::canvas::drop(items, k, {pos(rng), pos(rng)});
        if (!rulesHold(items)) {
            CHECK(false);
            break;
        }
    }
}

TEST(canvas_moving_a_bridge_leaves_no_island) {
    // Root, A, B in a row; A dropped right of B used to leave A + B as an island.
    std::vector<Item> items{{"root", {0, 0, 264, 100}, false, true},
                            {"a", {280, 0, 264, 100}},
                            {"b", {560, 0, 264, 100}}};
    REQUIRE(allConnected(items));
    app::canvas::drop(items, 1, {840.f, 0.f});
    CHECK(rulesHold(items));
    CHECK(allConnected(items));
    CHECK(items[1].rect.x > items[2].rect.x);  // the island kept its shape: B, then A
}

TEST(canvas_normalize_moves_islands_as_a_whole) {
    std::vector<Item> items{{"root", {0, 0, 100, 100}, false, true},
                            {"a", {500, 300, 100, 100}},
                            {"b", {616, 300, 100, 100}}};  // a and b touch, far from the root
    app::canvas::normalize(items);
    CHECK(allConnected(items));
    CHECK(app::canvas::touching(items[1].rect, items[2].rect));
}

TEST(canvas_every_widget_stays_connected_to_the_root_after_random_drops) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> pos(-300.f, 900.f);
    std::uniform_real_distribution<float> height(96.f, 320.f);
    std::vector<Item> items;
    for (int i = 0; i < 8; ++i) {
        const ui::Vec2 size{i == 3 ? 185.f : 264.f, height(rng)};
        const ui::Vec2 p = app::canvas::placeNew(items, size, 380.f);
        items.push_back({std::to_string(i), {p.x, p.y, size.x, size.y}, false, i == 0});
    }
    REQUIRE(allConnected(items));
    for (int step = 0; step < 400; ++step) {
        const std::size_t k = static_cast<std::size_t>(rng() % items.size());
        app::canvas::drop(items, k, {pos(rng), pos(rng)});
        if (!rulesHold(items) || !allConnected(items)) {
            CHECK(false);
            break;
        }
    }
}

TEST(fractal_is_bounded_with_equal_sibling_angles) {
    core::Document doc;
    auto map = doc.create(core::kRootId, ObjectKind::MindMap, "Mapa").value();
    std::vector<core::ObjectId> top;
    for (int i = 0; i < 3; ++i) top.push_back(doc.create(map, ObjectKind::MindNode, "t").value());
    for (int i = 0; i < 4; ++i) (void)doc.create(top[0], ObjectKind::MindNode, "s");
    (void)doc.create(top[0], ObjectKind::Note, "notes are not branches");
    core::ObjectId chain = top[1];
    for (int i = 0; i < 30; ++i) chain = doc.create(chain, ObjectKind::MindNode, "deep").value();

    const float r0 = 100.f;
    const auto nodes = app::fractal::layout(doc, map, {0, 0}, r0, 1e-20f);
    REQUIRE(nodes.size() > 30);
    const float kPi = 3.14159265f;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        // Every subtree stays inside the centre disc, however deep.
        CHECK(std::hypot(n.pos.x, n.pos.y) + n.bound <= r0 + 1e-3f);
        if (n.parent >= 0) {
            const auto& p = nodes[static_cast<std::size_t>(n.parent)];
            CHECK(n.bound <= p.bound * app::fractal::kMaxRatio + 1e-4f);
        }
    }
    // Centre: 3 branches 120° apart. top[0]: 4 branches + incoming edge, 72° apart.
    auto angleOf = [&](const core::ObjectId& id) {
        for (const auto& n : nodes)
            if (n.id == id) return n.angle;
        return 0.f;
    };
    CHECK(std::fabs(angleOf(top[1]) - angleOf(top[0]) - 2 * kPi / 3) < 1e-4f);
    const auto kids = doc.children(top[0]);
    std::vector<float> a;
    for (const auto& n : nodes)
        if (n.parent >= 0 && nodes[static_cast<std::size_t>(n.parent)].id == top[0]) a.push_back(n.angle);
    REQUIRE(a.size() == 4);
    for (std::size_t i = 1; i < a.size(); ++i) CHECK(std::fabs(a[i] - a[i - 1] - 2 * kPi / 5) < 1e-4f);
    // ...and the first branch is 72° away from the edge back to the centre.
    CHECK(std::fabs(a[0] - (angleOf(top[0]) + kPi) - 2 * kPi / 5) < 1e-4f);
    (void)kids;
}

TEST(fractal_ratio_converges) {
    // r = sin(a/2)/(1+sin(a/2)) is below 1/2 for every branching factor.
    for (std::size_t slots = 1; slots < 50; ++slots) {
        const float r = app::fractal::shrinkRatio(slots);
        CHECK(r > 0.f);
        CHECK(r <= app::fractal::kMaxRatio);
    }
}
