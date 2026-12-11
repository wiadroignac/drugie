#pragma once
// Layout rules of a task's 2D canvas (pure geometry, no rendering).
//
// Widgets (lists, calendars, mind maps, notes) can be moved freely, but two
// widgets touch only separated by exactly `gap` (the enforced padding) and
// sharing at least kMinShared of an edge, and every widget is connected to the
// root (the description card; fixed items count as roots too) through a chain
// of touching widgets: there are no islands. Dropping a widget between others
// squeezes it in: the widgets in the way are pushed along the axis on which
// they lie relative to the drop (down a column, sideways along a row). A group
// of widgets cut off from the root (an island, e.g. after its bridge was moved
// away) moves as a whole, keeping its shape, the shortest way to touch the
// connected part again.
//
// Fixed items (the description card and the map of a thought's canvas) are
// never moved: nothing is dropped onto them and overlaps move the others.

#include <optional>
#include <vector>

#include "drugie/core/Id.hpp"
#include "drugie/ui/Geometry.hpp"

namespace drugie::app::canvas {

inline constexpr float kGap = 16.f;
inline constexpr float kMinShared = 24.f;

struct Item {
    core::ObjectId id;
    ui::Rect rect;  // canvas coordinates
    bool fixed = false;
    bool root = false;  // everything stays connected to it (the description card)
};

// Exactly `gap` apart on one axis, sharing enough edge on the other.
bool touching(const ui::Rect& a, const ui::Rect& b, float gap = kGap);
// Closer than `gap` (overlapping counts too).
bool colliding(const ui::Rect& a, const ui::Rect& b, float gap = kGap);
bool hasNeighbour(const std::vector<Item>& items, std::size_t index, float gap = kGap);
// Items connected to a root or fixed item through touching items (all true
// when there is no root nor fixed item but everything is one group).
std::vector<bool> connectedToRoot(const std::vector<Item>& items, float gap = kGap);
ui::Rect bounds(const std::vector<Item>& items);

// Moves items[moving] to the allowed spot nearest `wanted` (its desired
// top-left). Prefers free spots; when the drop lands between widgets it
// squeezes in and pushes the others away. Ends with normalize().
void drop(std::vector<Item>& items, std::size_t moving, ui::Vec2 wanted, float gap = kGap);

// Restores the rules after sizes changed or a widget left: removes overlaps
// (pushing widgets down/right) and reconnects islands to the root (without a
// root: widgets without a neighbour re-attach to the nearest one).
// `pinned` (if any) is never moved by overlap resolution.
void normalize(std::vector<Item>& items, float gap = kGap, std::optional<std::size_t> pinned = {});

// Top-left for a new widget of `size`: next to the existing ones, filling a
// row up to `rowWidth`, then starting below.
ui::Vec2 placeNew(const std::vector<Item>& items, ui::Vec2 size, float rowWidth, float gap = kGap);

// Top-left for a new widget of `size`: the free spot touching a widget that
// is nearest to `target` (e.g. notes around a thought's map).
ui::Vec2 placeNear(const std::vector<Item>& items, ui::Vec2 size, ui::Vec2 target, float gap = kGap);

// A bounded canvas (no touching rules) still keeps its elements apart: the
// top-left nearest `wanted` where items[moving] fits inside `bounds` (0,0 to
// bounds) without coming closer than `gap` to any other item ("hitboxes").
ui::Vec2 nearestFree(const std::vector<Item>& items, std::size_t moving, ui::Vec2 wanted, ui::Vec2 bounds,
                     float gap = kGap);
// The same for every item in order: each later one moves off the earlier ones.
void separate(std::vector<Item>& items, ui::Vec2 bounds, float gap = kGap);

}  // namespace drugie::app::canvas
