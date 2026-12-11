#include "drugie/app/CanvasLayout.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace drugie::app::canvas {

using ui::Rect;
using ui::Vec2;

namespace {

constexpr float kEps = 0.5f;
constexpr float kAlignSnap = 20.f;    // edges this close to a neighbour's edge align with it
constexpr float kSqueezeBias = 48.f;  // how much closer a squeeze spot must be than a free one

enum class Side { Right, Left, Below, Above };

struct Candidate {
    Rect rect;
    float dist = 0.f;
    bool free = true;
    bool blocked = false;  // on a fixed item: never allowed
};

float sharedSpan(float a0, float a1, float b0, float b1) { return std::min(a1, b1) - std::max(a0, b0); }
float requiredShare(float a, float b) { return std::min({kMinShared, a * 0.5f, b * 0.5f}); }

// Position along one axis for a rect of `size` next to the span [o0, o1]:
// as close to `want` as possible while sharing `need`, snapping to aligned edges.
float slide(float want, float size, float o0, float o1, float need) {
    float lo = o0 - size + need, hi = o1 - need;
    if (lo > hi) lo = hi = (o0 + o1 - size) / 2;
    float v = want;
    if (std::fabs(want - o0) < kAlignSnap) v = o0;
    else if (std::fabs(want + size - o1) < kAlignSnap) v = o1 - size;
    return std::round(std::clamp(v, lo, hi));
}

void candidatesAround(const Rect& o, Vec2 size, Vec2 want, float gap, std::vector<Candidate>& out) {
    const float y = slide(want.y, size.y, o.y, o.bottom(), requiredShare(size.y, o.h));
    const float x = slide(want.x, size.x, o.x, o.right(), requiredShare(size.x, o.w));
    out.push_back({{o.right() + gap, y, size.x, size.y}});
    out.push_back({{o.x - gap - size.x, y, size.x, size.y}});
    out.push_back({{x, o.bottom() + gap, size.x, size.y}});
    out.push_back({{x, o.y - gap - size.y, size.x, size.y}});
}

// Candidate spots for items[index] touching any other item, scored against `want`.
std::vector<Candidate> candidates(const std::vector<Item>& items, std::size_t index, Vec2 want, float gap) {
    const Rect& self = items[index].rect;
    std::vector<Candidate> out;
    for (std::size_t j = 0; j < items.size(); ++j) {
        if (j != index) candidatesAround(items[j].rect, {self.w, self.h}, want, gap, out);
    }
    for (Candidate& c : out) {
        c.dist = std::hypot(c.rect.x - want.x, c.rect.y - want.y);
        for (std::size_t j = 0; j < items.size(); ++j) {
            if (j == index || !colliding(c.rect, items[j].rect, gap)) continue;
            c.free = false;
            if (items[j].fixed) c.blocked = true;
        }
    }
    return out;
}

// How much two spans overlap, relative to the shorter one (0..1).
float overlapRatio(float a0, float a1, float b0, float b1) {
    return std::max(0.f, sharedSpan(a0, a1, b0, b1)) / std::max(1.f, std::min(a1 - a0, b1 - b0));
}

// Direction in which `q` gets out of the way of `p`. Widgets in the same row
// (clearly more overlap vertically than horizontally) move sideways, all
// others - widgets in the same column, or a drop right on top of one - move
// vertically; either way towards the side where their centre lies, down or
// right unless it is clearly up or left.
Side awayFrom(const Rect& p, const Rect& q) {
    const Vec2 pc = p.center(), qc = q.center();
    const float ox = overlapRatio(p.x, p.right(), q.x, q.right());
    const float oy = overlapRatio(p.y, p.bottom(), q.y, q.bottom());
    if (oy > ox + 0.25f) return qc.x >= pc.x - 0.25f * std::min(p.w, q.w) ? Side::Right : Side::Left;
    return qc.y >= pc.y - 0.25f * std::min(p.h, q.h) ? Side::Below : Side::Above;
}

// Pushes everything that collides with items[from] out of its way, and so on
// recursively; widgets pushed by a pushed widget keep moving the same way.
// The first direction is judged from `intent`, where the user put the widget
// before it snapped (the snapped spot may sit exactly on top of another one).
void push(std::vector<Item>& items, std::size_t from, const Rect& intent, float gap) {
    struct Step {
        std::size_t index;
        std::optional<Side> dir;  // empty for the dropped widget itself
    };
    std::vector<Step> queue{{from, std::nullopt}};
    std::size_t guard = items.size() * items.size() * 4 + 16;
    while (!queue.empty() && guard-- > 0) {
        const Step step = queue.front();
        queue.erase(queue.begin());
        const std::size_t p = step.index;
        const Rect pr = items[p].rect;
        for (std::size_t q = 0; q < items.size(); ++q) {
            if (q == p || q == from || items[q].fixed || !colliding(pr, items[q].rect, gap)) continue;
            Rect& r = items[q].rect;
            const Side dir = step.dir ? *step.dir : awayFrom(intent, r);
            switch (dir) {
                case Side::Right: r.x = pr.right() + gap; break;
                case Side::Left: r.x = pr.x - gap - r.w; break;
                case Side::Below: r.y = pr.bottom() + gap; break;
                case Side::Above: r.y = pr.y - gap - r.h; break;
            }
            queue.push_back({q, dir});
        }
    }
}

const Candidate* nearest(const std::vector<Candidate>& cs, bool freeOnly) {
    const Candidate* best = nullptr;
    for (const Candidate& c : cs) {
        if (c.blocked || (freeOnly && !c.free)) continue;
        if (!best || c.dist < best->dist) best = &c;
    }
    return best;
}

// Moves an isolated item next to its nearest neighbour.
void attach(std::vector<Item>& items, std::size_t index, float gap) {
    const Rect r = items[index].rect;
    const auto cs = candidates(items, index, {r.x, r.y}, gap);
    if (const Candidate* c = nearest(cs, true)) {
        items[index].rect = c->rect;
    } else if ((c = nearest(cs, false))) {
        items[index].rect = c->rect;
        push(items, index, r, gap);
    }
}

// Items reachable from the seeds through touching items.
std::vector<bool> reachable(const std::vector<Item>& items, std::vector<std::size_t> stack, float gap) {
    std::vector<bool> seen(items.size(), false);
    for (std::size_t s : stack) seen[s] = true;
    while (!stack.empty()) {
        const std::size_t i = stack.back();
        stack.pop_back();
        for (std::size_t j = 0; j < items.size(); ++j) {
            if (seen[j] || !touching(items[i].rect, items[j].rect, gap)) continue;
            seen[j] = true;
            stack.push_back(j);
        }
    }
    return seen;
}

std::vector<std::size_t> seeds(const std::vector<Item>& items) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].root || items[i].fixed) out.push_back(i);
    return out;
}

// Moves the island (items cut off from the connected part) as a whole, the
// shortest way to a free spot where one of its items touches a connected item.
bool moveIsland(std::vector<Item>& items, const std::vector<std::size_t>& island, const std::vector<bool>& connected,
                float gap) {
    std::vector<bool> in(items.size(), false);
    for (std::size_t i : island) in[i] = true;
    bool found = false;
    Vec2 best{};
    float bestDist = 0.f;
    std::vector<Candidate> cs;
    for (std::size_t m : island) {
        const Rect& mr = items[m].rect;
        cs.clear();
        for (std::size_t j = 0; j < items.size(); ++j)
            if (connected[j]) candidatesAround(items[j].rect, {mr.w, mr.h}, {mr.x, mr.y}, gap, cs);
        for (const Candidate& c : cs) {
            const Vec2 t{c.rect.x - mr.x, c.rect.y - mr.y};
            const float d = std::hypot(t.x, t.y);
            if (found && d >= bestDist) continue;
            bool free = true;
            for (std::size_t k : island) {
                const Rect moved = items[k].rect.translated(t.x, t.y);
                for (std::size_t o = 0; o < items.size() && free; ++o)
                    if (!in[o] && colliding(moved, items[o].rect, gap)) free = false;
                if (!free) break;
            }
            if (!free) continue;
            found = true;
            best = t;
            bestDist = d;
        }
    }
    if (!found) return false;
    for (std::size_t k : island) items[k].rect = items[k].rect.translated(best.x, best.y);
    return true;
}

// Moves items[index] to the nearest spot touching a connected item (pushing
// others out of the way when no spot is free).
void attachTo(std::vector<Item>& items, std::size_t index, const std::vector<bool>& connected, float gap) {
    const Rect r = items[index].rect;
    std::vector<Candidate> cs;
    for (std::size_t j = 0; j < items.size(); ++j)
        if (connected[j] && j != index) candidatesAround(items[j].rect, {r.w, r.h}, {r.x, r.y}, gap, cs);
    for (Candidate& c : cs) {
        c.dist = std::hypot(c.rect.x - r.x, c.rect.y - r.y);
        for (std::size_t j = 0; j < items.size(); ++j) {
            if (j == index || !colliding(c.rect, items[j].rect, gap)) continue;
            c.free = false;
            if (items[j].fixed) c.blocked = true;
        }
    }
    if (const Candidate* c = nearest(cs, true)) {
        items[index].rect = c->rect;
    } else if ((c = nearest(cs, false))) {
        items[index].rect = c->rect;
        push(items, index, r, gap);
    }
}

std::vector<std::size_t> readingOrder(const std::vector<Item>& items) {
    std::vector<std::size_t> order(items.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const Rect &ra = items[a].rect, &rb = items[b].rect;
        return ra.y != rb.y ? ra.y < rb.y : ra.x < rb.x;
    });
    return order;
}

}  // namespace

bool touching(const Rect& a, const Rect& b, float gap) {
    const bool sideBySide = std::fabs(b.x - (a.right() + gap)) < kEps || std::fabs(a.x - (b.right() + gap)) < kEps;
    if (sideBySide && sharedSpan(a.y, a.bottom(), b.y, b.bottom()) >= requiredShare(a.h, b.h) - kEps) return true;
    const bool stacked = std::fabs(b.y - (a.bottom() + gap)) < kEps || std::fabs(a.y - (b.bottom() + gap)) < kEps;
    return stacked && sharedSpan(a.x, a.right(), b.x, b.right()) >= requiredShare(a.w, b.w) - kEps;
}

bool colliding(const Rect& a, const Rect& b, float gap) {
    return a.x < b.right() + gap - kEps && b.x < a.right() + gap - kEps && a.y < b.bottom() + gap - kEps &&
           b.y < a.bottom() + gap - kEps;
}

bool hasNeighbour(const std::vector<Item>& items, std::size_t index, float gap) {
    for (std::size_t j = 0; j < items.size(); ++j) {
        if (j != index && touching(items[index].rect, items[j].rect, gap)) return true;
    }
    return false;
}

std::vector<bool> connectedToRoot(const std::vector<Item>& items, float gap) {
    if (items.empty()) return {};
    auto s = seeds(items);
    if (s.empty()) s.push_back(0);
    return reachable(items, std::move(s), gap);
}

Rect bounds(const std::vector<Item>& items) {
    if (items.empty()) return {};
    float x0 = items[0].rect.x, y0 = items[0].rect.y, x1 = items[0].rect.right(), y1 = items[0].rect.bottom();
    for (const Item& it : items) {
        x0 = std::min(x0, it.rect.x);
        y0 = std::min(y0, it.rect.y);
        x1 = std::max(x1, it.rect.right());
        y1 = std::max(y1, it.rect.bottom());
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

void drop(std::vector<Item>& items, std::size_t moving, Vec2 wanted, float gap) {
    if (moving >= items.size()) return;
    Rect& m = items[moving].rect;
    if (items.size() == 1) {
        m.x = std::round(wanted.x);
        m.y = std::round(wanted.y);
        return;
    }
    const auto cs = candidates(items, moving, wanted, gap);
    const Candidate* free = nearest(cs, true);
    const Candidate* any = nearest(cs, false);
    const Candidate* pick = free;
    if (any && (!free || any->dist + kSqueezeBias < free->dist)) pick = any;
    if (!pick) return;
    const Rect intent{wanted.x, wanted.y, m.w, m.h};
    m = pick->rect;
    if (!pick->free) push(items, moving, intent, gap);  // squeeze in between
    normalize(items, gap, moving);
}

void normalize(std::vector<Item>& items, float gap, std::optional<std::size_t> pinned) {
    const std::size_t n = items.size();
    // 1. Overlaps: the later widget (reading order) moves down or right,
    //    whichever is shorter. Moves only grow x/y, so this terminates.
    for (int pass = 0; pass < 64; ++pass) {
        bool changed = false;
        const auto order = readingOrder(items);
        for (std::size_t ai = 0; ai < n; ++ai) {
            for (std::size_t bi = ai + 1; bi < n; ++bi) {
                std::size_t anchor = order[ai], mover = order[bi];
                if (!colliding(items[anchor].rect, items[mover].rect, gap)) continue;
                const auto stays = [&](std::size_t i) { return items[i].fixed || (pinned && i == *pinned); };
                if (stays(mover)) std::swap(anchor, mover);
                if (stays(mover)) continue;  // two items that never move
                const Rect& a = items[anchor].rect;
                Rect& b = items[mover].rect;
                const float down = a.bottom() + gap - b.y;
                const float right = a.right() + gap - b.x;
                if (down <= right) b.y += down;
                else b.x += right;
                changed = true;
            }
        }
        if (!changed) break;
    }
    if (n < 2) return;
    // 2. No islands: everything connected to the root (islands move as a whole).
    if (const auto s = seeds(items); !s.empty()) {
        for (std::size_t pass = 0; pass < 2 * n + 4; ++pass) {
            const std::vector<bool> connected = reachable(items, s, gap);
            std::optional<std::size_t> first;
            for (std::size_t i : readingOrder(items)) {
                if (!connected[i]) {
                    first = i;
                    break;
                }
            }
            if (!first) return;
            // Its island: what it reaches without the connected part.
            std::vector<Item> rest = items;
            std::vector<std::size_t> island;
            for (std::size_t i = 0; i < n; ++i)
                if (connected[i]) rest[i].rect = {-1e9f, -1e9f, 0.f, 0.f};  // out of reach
            const std::vector<bool> mine = reachable(rest, {*first}, gap);
            for (std::size_t i = 0; i < n; ++i)
                if (mine[i] && !items[i].fixed) island.push_back(i);
            if (!moveIsland(items, island, connected, gap)) attachTo(items, *first, connected, gap);
        }
        return;
    }
    // Without a root: every widget needs a neighbour.
    for (int pass = 0; pass < 4; ++pass) {
        bool ok = true;
        for (std::size_t i : readingOrder(items)) {
            if (!items[i].fixed && !hasNeighbour(items, i, gap)) {
                attach(items, i, gap);
                ok = false;
            }
        }
        if (ok) break;
    }
}

Vec2 placeNew(const std::vector<Item>& items, Vec2 size, float rowWidth, float gap) {
    if (items.empty()) return {0.f, 0.f};
    const Rect b = bounds(items);
    const Vec2 target = b.w + gap + size.x <= rowWidth ? Vec2{b.right() + gap, b.y} : Vec2{b.x, b.bottom() + gap};
    // Spots next to every widget, aligned with its top or left edge (columns).
    std::vector<Candidate> cs;
    for (const Item& it : items) candidatesAround(it.rect, size, {it.rect.x, it.rect.y}, gap, cs);
    for (Candidate& c : cs) {
        c.dist = std::hypot(c.rect.x - target.x, c.rect.y - target.y);
        for (const Item& it : items) {
            if (colliding(c.rect, it.rect, gap)) {
                c.free = false;
                break;
            }
        }
    }
    // Highest free spot within the row width, never above or left of the
    // existing layout (fills gaps like a masonry grid, keeps creation order)...
    const Candidate* best = nullptr;
    for (const Candidate& c : cs) {
        if (!c.free || c.rect.x < b.x - kEps || c.rect.y < b.y - kEps ||
            c.rect.right() > b.x + std::max(rowWidth, size.x) + kEps)
            continue;
        if (!best || c.rect.y < best->rect.y - kEps || (std::fabs(c.rect.y - best->rect.y) < kEps && c.rect.x < best->rect.x))
            best = &c;
    }
    // ...otherwise the free spot nearest to the end of the layout.
    if (!best) best = nearest(cs, true);
    if (best) return {best->rect.x, best->rect.y};
    return {b.x, b.bottom() + gap};
}

Vec2 placeNear(const std::vector<Item>& items, Vec2 size, Vec2 target, float gap) {
    if (items.empty()) return {0.f, 0.f};
    std::vector<Candidate> cs;
    const Vec2 want{target.x - size.x / 2, target.y - size.y / 2};
    for (const Item& it : items) candidatesAround(it.rect, size, want, gap, cs);
    const Candidate* best = nullptr;
    for (Candidate& c : cs) {
        for (const Item& it : items) {
            if (colliding(c.rect, it.rect, gap)) {
                c.free = false;
                break;
            }
        }
        if (!c.free) continue;
        c.dist = std::hypot(c.rect.center().x - target.x, c.rect.center().y - target.y);
        if (!best || c.dist < best->dist) best = &c;
    }
    if (best) return {best->rect.x, best->rect.y};
    const Rect b = bounds(items);
    return {b.x, b.bottom() + gap};
}

Vec2 nearestFree(const std::vector<Item>& items, std::size_t moving, Vec2 wanted, Vec2 bounds, float gap) {
    const Rect self = items[moving].rect;
    const auto clampIn = [&](Vec2 p) {
        return Vec2{std::clamp(p.x, 0.f, std::max(0.f, bounds.x - self.w)), std::clamp(p.y, 0.f, std::max(0.f, bounds.y - self.h))};
    };
    const auto freeAt = [&](Vec2 p) {
        const Rect r{p.x, p.y, self.w, self.h};
        for (std::size_t j = 0; j < items.size(); ++j)
            if (j != moving && colliding(r, items[j].rect, gap)) return false;
        return true;
    };
    wanted = clampIn(wanted);
    if (freeAt(wanted)) return wanted;
    // Candidates: beside each other item (on each side, kept as close to `wanted` as it allows).
    std::vector<float> xs{wanted.x}, ys{wanted.y};
    for (std::size_t j = 0; j < items.size(); ++j) {
        if (j == moving) continue;
        const Rect& o = items[j].rect;
        xs.push_back(o.x - gap - self.w);
        xs.push_back(o.right() + gap);
        ys.push_back(o.y - gap - self.h);
        ys.push_back(o.bottom() + gap);
    }
    Vec2 best = wanted;
    float bestD = -1.f;
    for (float x : xs) {
        for (float y : ys) {
            const Vec2 p = clampIn({x, y});
            if (!freeAt(p)) continue;
            const float d = (p.x - wanted.x) * (p.x - wanted.x) + (p.y - wanted.y) * (p.y - wanted.y);
            if (bestD < 0.f || d < bestD) {
                best = p;
                bestD = d;
            }
        }
    }
    return best;  // nothing free: where it was wanted
}

void separate(std::vector<Item>& items, Vec2 bounds, float gap) {
    for (std::size_t i = 1; i < items.size(); ++i) {
        std::vector<Item> before(items.begin(), items.begin() + static_cast<std::ptrdiff_t>(i + 1));
        const Vec2 p = nearestFree(before, i, {items[i].rect.x, items[i].rect.y}, bounds, gap);
        items[i].rect.x = p.x;
        items[i].rect.y = p.y;
    }
}

}  // namespace drugie::app::canvas
