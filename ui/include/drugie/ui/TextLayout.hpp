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
    // Where the run comes from in an edited source string (for caret
    // placement). A plain run maps byte by byte from `source`; an atomic run
    // (a link showing its target's title) stands for [source, sourceEnd).
    std::size_t source = 0;
    std::size_t sourceEnd = 0;
    bool atomic = false;
};

struct PlacedFragment {
    std::string text;
    Vec2 pos;              // relative to the block origin
    float width = 0.f;
    Color color;
    int tag = -1;
    bool underline = false;
    std::size_t srcBegin = 0, srcEnd = 0;  // source range (see TextRun)
    bool atomic = false;
};

struct TextBlock {
    std::vector<PlacedFragment> fragments;
    float height = 0.f;
    Vec2 caret;            // position just after the last character
    float lineHeight = 0.f;
    // Line starts after hard line breaks: source offset after the '\n' -> position.
    std::vector<std::pair<std::size_t, Vec2>> breaks;
    std::size_t srcEnd = 0;  // source offset of the end of the text
};

TextBlock layoutRuns(Renderer& r, const std::vector<TextRun>& runs, TextStyle style, float maxWidth);
void drawTextBlock(Renderer& r, const TextBlock& block, Vec2 origin, TextStyle style);

// Caret support for runs built with source offsets: position (top of the line)
// of the caret at source offset `offset`, and the caret offset nearest to `p`
// (both relative to the block origin). Offsets inside atomic runs snap to
// their ends.
Vec2 caretPosition(Renderer& r, const TextBlock& block, TextStyle style, std::size_t offset);
std::size_t caretOffsetAt(Renderer& r, const TextBlock& block, TextStyle style, Vec2 p);

// Single line, shortened with "…" to fit `maxWidth`.
std::string ellipsize(Renderer& r, std::string_view text, TextStyle style, float maxWidth);

}  // namespace drugie::ui
