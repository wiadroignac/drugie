#pragma once
// Geometry of the mind map as a fractal of branches (pure, no rendering).
//
// The opened thought sits in the centre and its sub-thoughts branch out at
// equal angles (360°/k). Every deeper thought keeps the edge it grew from as
// one of its "slots", so its k sub-thoughts plus that edge are spaced evenly:
// the angle between co-branches is always 360°/(k+1).
//
// Each thought owns a bounding disc of radius R. A child's disc has radius
// R' = r·R and its centre lies at distance R - R' from the parent, so the
// child's whole subtree stays inside the parent's disc. With sibling angle α
// the discs of neighbouring children just touch when
//
//     r = sin(α/2) / (1 + sin(α/2))
//
// and r is additionally capped at kMaxRatio < 1/2. Since every level shrinks
// by at least that factor, the total size is a convergent geometric series:
// the whole fractal, at any depth, fits inside the centre disc of radius R0.

#include <cstddef>
#include <vector>

#include "drugie/core/Document.hpp"
#include "drugie/ui/Geometry.hpp"

namespace drugie::app::fractal {

inline constexpr float kMaxRatio = 0.42f;   // keeps a child's disc clear of the parent's node
inline constexpr float kNodeRatio = 0.15f;  // node circle radius as a fraction of its disc

struct Node {
    core::ObjectId id;
    ui::Vec2 pos;
    float bound = 0.f;    // radius of the disc holding this thought's subtree
    float radius = 0.f;   // radius of the drawn circle
    float angle = 0.f;    // direction of the edge from the parent (radians)
    int depth = 0;
    int parent = -1;      // index into the layout, -1 for the centre
    bool hiddenChildren = false;  // has sub-thoughts too small to draw
};

// Shrink factor for children spaced by 2π/slots.
float shrinkRatio(std::size_t slots);

// Lays out `centerId` (a mind map or thought) and its sub-thoughts, recursing
// until discs get smaller than `minBound`. Element 0 is the centre.
std::vector<Node> layout(const core::Document& doc, const core::ObjectId& centerId, ui::Vec2 center, float r0,
                         float minBound = 3.f);

// Uniformly zooms the layout around `center` so the drawn nodes reach `r0`
// (the bounding discs are rarely filled), by at most `maxZoom`.
void fit(std::vector<Node>& nodes, ui::Vec2 center, float r0, float maxZoom = 1.8f);

// Sub-thoughts (branches) of an object, i.e. its MindNode children.
std::vector<const core::Object*> branches(const core::Document& doc, const core::ObjectId& id);

}  // namespace drugie::app::fractal
