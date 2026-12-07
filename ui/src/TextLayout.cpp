#include "drugie/ui/TextLayout.hpp"

#include <cmath>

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

    block.lineHeight = lh;
    const TextRun* current = nullptr;
    auto place = [&](std::string_view text, float w, const TextRun& run) {
        PlacedFragment f{std::string(text), {x, y}, w, run.color, run.tag, run.underline};
        f.atomic = run.atomic;
        if (run.atomic) {
            f.srcBegin = run.source;
            f.srcEnd = run.sourceEnd;
        } else {
            f.srcBegin = run.source + static_cast<std::size_t>(text.data() - run.text.data());
            f.srcEnd = f.srcBegin + text.size();
        }
        block.fragments.push_back(std::move(f));
        x += w;
    };

    for (const TextRun& run : runs) {
        current = &run;
        block.srcEnd = run.atomic ? run.sourceEnd : run.source + run.text.size();
        for (std::string_view tok : tokenize(run.text)) {
            if (tok == "\n") {
                x = 0.f;
                y += lh;
                if (!run.atomic) {
                    const std::size_t after = run.source + static_cast<std::size_t>(tok.data() - run.text.data()) + 1;
                    block.breaks.emplace_back(after, Vec2{0.f, y});
                }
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
    (void)current;
    block.caret = {x, y};
    block.height = y + lh;
    return block;
}

Vec2 caretPosition(Renderer& r, const TextBlock& block, TextStyle style, std::size_t offset) {
    // Inside a fragment (a soft-wrapped line start wins over the previous line's end).
    for (const PlacedFragment& f : block.fragments) {
        if (offset < f.srcBegin || offset >= f.srcEnd) continue;
        if (f.atomic || offset == f.srcBegin) return f.pos;
        return {f.pos.x + r.measureText(std::string_view(f.text).substr(0, offset - f.srcBegin), style).x, f.pos.y};
    }
    for (const auto& [src, pos] : block.breaks) {
        if (src == offset) return pos;
    }
    for (auto it = block.fragments.rbegin(); it != block.fragments.rend(); ++it) {
        if (it->srcEnd == offset) return {it->pos.x + it->width, it->pos.y};
    }
    if (offset == 0) return {0.f, 0.f};
    return block.caret;
}

std::size_t caretOffsetAt(Renderer& r, const TextBlock& block, TextStyle style, Vec2 p) {
    const float lh = block.lineHeight > 0.f ? block.lineHeight : r.lineHeight(style);
    if (p.y < 0.f) p.y = 0.f;
    const float lineY = std::floor(p.y / lh) * lh;
    const PlacedFragment* first = nullptr;
    const PlacedFragment* last = nullptr;
    for (const PlacedFragment& f : block.fragments) {
        if (std::fabs(f.pos.y - lineY) > 0.5f) continue;
        if (!first) first = &f;
        last = &f;
        if (p.x < f.pos.x || p.x > f.pos.x + f.width) continue;
        if (f.atomic) return p.x < f.pos.x + f.width / 2 ? f.srcBegin : f.srcEnd;
        // Nearest code point boundary inside the fragment.
        std::string_view t = f.text;
        std::size_t best = 0;
        float bestD = std::fabs(p.x - f.pos.x);
        for (std::size_t i = 0; i < t.size();) {
            i += utf8::codepointLength(t, i);
            const float d = std::fabs(p.x - (f.pos.x + r.measureText(t.substr(0, i), style).x));
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
        return f.srcBegin + best;
    }
    if (first && p.x < first->pos.x) return first->srcBegin;
    if (last) {
        // End of the line; a soft-wrapped line ends before its trailing space.
        std::size_t end = last->srcEnd;
        if (!last->atomic && !last->text.empty() && last->text.back() == ' ' &&
            &*block.fragments.rbegin() != last) {
            const PlacedFragment* next = last + 1;
            if (next->pos.y > last->pos.y + 0.5f && next->srcBegin == last->srcEnd) --end;
        }
        return end;
    }
    for (const auto& [src, pos] : block.breaks) {
        if (std::fabs(pos.y - lineY) < 0.5f) return src;
    }
    if (lineY <= 0.f) return 0;
    return block.srcEnd;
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
