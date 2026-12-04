#include "drugie/ui/TextLayout.hpp"

#include "drugie/ui/Utf8.hpp"

namespace drugie::ui {

namespace {

// Splits text into tokens: "word " (word + trailing spaces) and "\n".
std::vector<std::string_view> tokenize(std::string_view s) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '\n') {
            out.push_back(s.substr(i, 1));
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != '\n') ++j;
        while (j < s.size() && s[j] == ' ') ++j;
        out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

}  // namespace

TextBlock layoutRuns(Renderer& r, const std::vector<TextRun>& runs, TextStyle style, float maxWidth) {
    TextBlock block;
    const float lh = r.lineHeight(style);
    float x = 0.f, y = 0.f;

    auto place = [&](std::string_view text, float w, const TextRun& run) {
        block.fragments.push_back({std::string(text), {x, y}, w, run.color, run.tag, run.underline});
        x += w;
    };

    for (const TextRun& run : runs) {
        for (std::string_view tok : tokenize(run.text)) {
            if (tok == "\n") {
                x = 0.f;
                y += lh;
                continue;
            }
            float w = r.measureText(tok, style).x;
            if (x > 0.f && x + w > maxWidth) {
                // Trailing spaces may hang past the edge; only wrap for real glyphs.
                std::string_view trimmed = tok;
                while (!trimmed.empty() && trimmed.back() == ' ') trimmed.remove_suffix(1);
                if (x + r.measureText(trimmed, style).x > maxWidth) {
                    x = 0.f;
                    y += lh;
                }
            }
            if (w <= maxWidth || x > 0.f) {
                place(tok, w, run);
                continue;
            }
            // A single word longer than the line: break it by code points.
            std::size_t start = 0;
            while (start < tok.size()) {
                std::size_t end = start;
                float lastW = 0.f;
                while (end < tok.size()) {
                    const std::size_t next = end + utf8::codepointLength(tok, end);
                    const float cw = r.measureText(tok.substr(start, next - start), style).x;
                    if (cw > maxWidth - x && end > start) break;
                    end = next;
                    lastW = cw;
                }
                place(tok.substr(start, end - start), lastW, run);
                start = end;
                if (start < tok.size()) {
                    x = 0.f;
                    y += lh;
                }
            }
        }
    }
    block.caret = {x, y};
    block.height = y + lh;
    return block;
}

void drawTextBlock(Renderer& r, const TextBlock& block, Vec2 origin, TextStyle style) {
    const float lh = r.lineHeight(style);
    for (const PlacedFragment& f : block.fragments) {
        const Vec2 p = origin + f.pos;
        r.drawText(f.text, p, style, f.color);
        if (f.underline) {
            std::string_view t = f.text;
            float w = f.width;
            if (!t.empty() && t.back() == ' ') {
                while (!t.empty() && t.back() == ' ') t.remove_suffix(1);
                w = r.measureText(t, style).x;
            }
            r.fillRect({p.x, p.y + lh - 3.f, w, 1.5f}, f.color);
        }
    }
}

std::string ellipsize(Renderer& r, std::string_view text, TextStyle style, float maxWidth) {
    if (r.measureText(text, style).x <= maxWidth) return std::string(text);
    static constexpr std::string_view kEllipsis = "…";
    std::string out(text);
    while (!out.empty()) {
        utf8::popBack(out);
        std::string candidate = out + std::string(kEllipsis);
        if (r.measureText(candidate, style).x <= maxWidth) return candidate;
    }
    return std::string(kEllipsis);
}

}  // namespace drugie::ui
