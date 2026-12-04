#pragma once
// Word-wrapping layout for mixed runs of text (plain text + tappable links).

#include <string>
#include <string_view>
#include <vector>

#include "drugie/ui/Renderer.hpp"

namespace drugie::ui {

struct TextRun {
    std::string text;
    Color color;
    int tag = -1;          // -1 for plain text, otherwise e.g. a link index
    bool underline = false;
};

struct PlacedFragment {
    std::string text;
    Vec2 pos;              // relative to the block origin
    float width = 0.f;
    Color color;
    int tag = -1;
    bool underline = false;
};

struct TextBlock {
    std::vector<PlacedFragment> fragments;
    float height = 0.f;
    Vec2 caret;            // position just after the last character
};

TextBlock layoutRuns(Renderer& r, const std::vector<TextRun>& runs, TextStyle style, float maxWidth);
void drawTextBlock(Renderer& r, const TextBlock& block, Vec2 origin, TextStyle style);

// Single line, shortened with "…" to fit `maxWidth`.
std::string ellipsize(Renderer& r, std::string_view text, TextStyle style, float maxWidth);

}  // namespace drugie::ui
