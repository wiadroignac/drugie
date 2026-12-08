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
inline constexpr Color kWeekend = Color::rgb(0xF4F1ED);  // subtle shade of Saturday / Sunday
inline constexpr Color kText = Color::rgb(0x1F2328);
inline constexpr Color kTextMuted = Color::rgb(0x6B7280);
inline constexpr Color kAccent = Color::rgb(0x3B6FD8);
inline constexpr Color kLink = Color::rgb(0x2F6FDB);
inline constexpr Color kDanger = Color::rgb(0xD64545);
inline constexpr Color kShadow = Color::rgb(0x000000, 28);
// The timeline: the present (now until the end of today) is the most vivid,
// with a pink axis; the past is greyer, the future cooler.
inline constexpr Color kPresent = Color::rgb(0xE8559A);
inline constexpr Color kPresentDeep = Color::rgb(0xB8306E);  // text in the present's colour
inline constexpr Color kPastBand = Color::rgb(0xECEAE6);
inline constexpr Color kPresentBand = Color::rgb(0xFCF4F8);
inline constexpr Color kFutureBand = Color::rgb(0xEFF1F5);
inline constexpr Color kPastInk = Color::rgb(0x9A9890);
inline constexpr Color kFutureInk = Color::rgb(0x7D889C);
inline constexpr Color kScrim = Color::rgb(0x000000, 110);

inline constexpr float kPad = 16.f;
inline constexpr float kTopBarHeight = 56.f;
inline constexpr float kTileHeight = 68.f;
inline constexpr float kTileGap = 10.f;
inline constexpr float kRadius = 14.f;
inline constexpr float kFabSize = 60.f;
inline constexpr float kRowHeight = 44.f;

Color kindColor(core::ObjectKind kind);
std::string_view kindDescription(core::ObjectKind kind);
std::string_view defaultTitle(core::ObjectKind kind);

inline constexpr float kWidgetWidth = 264.f;  // canvas widgets share one width

// "1 element", "3 elementy", "7 elementów"
std::string elementCount(std::size_t n);

// Polish calendar names. month: 1-12, weekday: 0 = Monday.
std::string_view monthName(int month);      // "grudzień"
std::string_view monthGenitive(int month);  // "grudnia"
std::string_view weekdayShort(int weekday); // "Pn"
std::string_view weekdayName(int weekday);  // "poniedziałek"

}  // namespace drugie::app::theme
