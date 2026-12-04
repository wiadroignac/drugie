#pragma once

#include <string>
#include <string_view>

#include "drugie/core/ObjectKind.hpp"
#include "drugie/ui/Geometry.hpp"

namespace drugie::app::theme {

using ui::Color;

inline constexpr Color kBackground = Color::rgb(0xF3F1EC);
inline constexpr Color kSurface = Color::rgb(0xFFFFFF);
inline constexpr Color kSurfaceAlt = Color::rgb(0xECE8E1);
inline constexpr Color kDivider = Color::rgb(0xE2DED6);
inline constexpr Color kText = Color::rgb(0x1F2328);
inline constexpr Color kTextMuted = Color::rgb(0x6B7280);
inline constexpr Color kAccent = Color::rgb(0x3B6FD8);
inline constexpr Color kLink = Color::rgb(0x2F6FDB);
inline constexpr Color kDanger = Color::rgb(0xD64545);
inline constexpr Color kShadow = Color::rgb(0x000000, 28);
inline constexpr Color kScrim = Color::rgb(0x000000, 110);

inline constexpr float kPad = 16.f;
inline constexpr float kTopBarHeight = 56.f;
inline constexpr float kTileHeight = 68.f;
inline constexpr float kTileGap = 10.f;
inline constexpr float kRadius = 14.f;
inline constexpr float kFabSize = 60.f;
inline constexpr float kRowHeight = 44.f;

Color kindColor(core::ObjectKind kind);
std::string_view kindGlyph(core::ObjectKind kind);
std::string_view kindDescription(core::ObjectKind kind);
std::string_view defaultTitle(core::ObjectKind kind);

// "1 element", "3 elementy", "7 elementów"
std::string elementCount(std::size_t n);

}  // namespace drugie::app::theme
