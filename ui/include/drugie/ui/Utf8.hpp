#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace drugie::ui::utf8 {

// Byte length of the code point starting at s[i] (1 for invalid bytes).
std::size_t codepointLength(std::string_view s, std::size_t i);
// Removes the last code point (no-op on empty strings).
void popBack(std::string& s);

}  // namespace drugie::ui::utf8
