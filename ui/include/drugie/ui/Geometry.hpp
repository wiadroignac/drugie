#pragma once

#include <algorithm>
#include <cstdint>

namespace drugie::ui {

// All UI coordinates are density-independent points ("dp").
struct Vec2 {
    float x = 0.f;
    float y = 0.f;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
};

struct Rect {
    float x = 0.f;
    float y = 0.f;
    float w = 0.f;
    float h = 0.f;

    float right() const { return x + w; }
    float bottom() const { return y + h; }
    Vec2 center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    bool contains(Vec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    Rect inset(float d) const { return {x + d, y + d, std::max(0.f, w - 2 * d), std::max(0.f, h - 2 * d)}; }
    Rect inset(float dx, float dy) const { return {x + dx, y + dy, std::max(0.f, w - 2 * dx), std::max(0.f, h - 2 * dy)}; }
    Rect translated(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
    bool intersects(const Rect& o) const { return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom(); }
    Rect intersection(const Rect& o) const {
        const float nx = std::max(x, o.x), ny = std::max(y, o.y);
        const float nr = std::min(right(), o.right()), nb = std::min(bottom(), o.bottom());
        return {nx, ny, std::max(0.f, nr - nx), std::max(0.f, nb - ny)};
    }
};

// Areas covered by system UI (status bar, notch, gesture bar).
struct Insets {
    float top = 0.f, bottom = 0.f, left = 0.f, right = 0.f;
    // A front camera as an island in the middle of the top edge (w == 0: none). The
    // screen around it is used: the top inset leaves it out, only the island is kept clear.
    Rect island{};

    // How far right a row spanning [y0, y1) from the left may reach without the island.
    float clearRight(float y0, float y1, float otherwise) const {
        if (island.w <= 0.f || y0 >= island.bottom() || y1 <= island.y) return otherwise;
        return std::min(otherwise, island.x - 8.f);
    }
    // Where something across the whole width may start (below the island).
    float clearTop() const { return std::max(top, island.w > 0.f ? island.bottom() + 4.f : 0.f); }
};

struct Color {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;

    static constexpr Color rgb(std::uint32_t hex, std::uint8_t alpha = 255) {
        return {static_cast<std::uint8_t>((hex >> 16) & 0xFF), static_cast<std::uint8_t>((hex >> 8) & 0xFF),
                static_cast<std::uint8_t>(hex & 0xFF), alpha};
    }
    constexpr Color withAlpha(std::uint8_t alpha) const { return {r, g, b, alpha}; }
};

}  // namespace drugie::ui
