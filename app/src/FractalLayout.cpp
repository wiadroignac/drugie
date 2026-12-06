#include "drugie/app/FractalLayout.hpp"

#include <algorithm>
#include <cmath>

namespace drugie::app::fractal {

namespace {
constexpr float kPi = 3.14159265358979f;

void grow(const core::Document& doc, std::vector<Node>& out, std::size_t index, float minBound) {
    const Node node = out[index];
    const auto kids = branches(doc, node.id);
    if (kids.empty()) return;
    const bool isCenter = node.parent < 0;
    // The centre spreads its branches around the full circle; deeper thoughts
    // keep one slot for the edge they grew from.
    const std::size_t slots = isCenter ? kids.size() : kids.size() + 1;
    const float step = 2 * kPi / static_cast<float>(slots);
    const float childBound = node.bound * shrinkRatio(slots);
    if (childBound < minBound) {
        out[index].hiddenChildren = true;
        return;
    }
    const float dist = node.bound - childBound;
    // Centre: first branch points up; with an even count it is rotated by half
    // a step, so straight down (where the centre's label is) stays free.
    const float start = -kPi / 2 + (kids.size() % 2 == 0 ? step / 2 : 0.f);
    for (std::size_t j = 0; j < kids.size(); ++j) {
        const float a = isCenter ? start + step * static_cast<float>(j)
                                 : node.angle + kPi + step * static_cast<float>(j + 1);
        Node c;
        c.id = kids[j]->id;
        c.angle = a;
        c.bound = childBound;
        c.radius = childBound * kNodeRatio;
        c.pos = {node.pos.x + std::cos(a) * dist, node.pos.y + std::sin(a) * dist};
        c.depth = node.depth + 1;
        c.parent = static_cast<int>(index);
        out.push_back(c);
        grow(doc, out, out.size() - 1, minBound);
    }
}
}  // namespace

float shrinkRatio(std::size_t slots) {
    slots = std::max<std::size_t>(slots, 2);
    const float s = std::sin(kPi / static_cast<float>(slots));
    return std::min(s / (1.f + s), kMaxRatio);
}

void fit(std::vector<Node>& nodes, ui::Vec2 center, float r0, float maxZoom) {
    float extent = 0.f;
    for (const Node& n : nodes) extent = std::max(extent, std::hypot(n.pos.x - center.x, n.pos.y - center.y) + n.radius);
    if (extent <= 0.f) return;
    const float f = std::clamp(r0 / extent, 1.f, maxZoom);
    for (Node& n : nodes) {
        n.pos = {center.x + (n.pos.x - center.x) * f, center.y + (n.pos.y - center.y) * f};
        n.bound *= f;
        n.radius *= f;
    }
}

std::vector<const core::Object*> branches(const core::Document& doc, const core::ObjectId& id) {
    auto kids = doc.children(id);
    std::erase_if(kids, [](const core::Object* o) { return o->kind != core::ObjectKind::MindNode; });
    return kids;
}

std::vector<Node> layout(const core::Document& doc, const core::ObjectId& centerId, ui::Vec2 center, float r0,
                         float minBound) {
    std::vector<Node> out;
    if (!doc.find(centerId)) return out;
    Node c;
    c.id = centerId;
    c.pos = center;
    c.bound = r0;
    c.radius = r0 * kNodeRatio;
    out.push_back(c);
    grow(doc, out, 0, minBound);
    return out;
}

}  // namespace drugie::app::fractal
