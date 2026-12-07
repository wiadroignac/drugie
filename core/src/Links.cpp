#include "drugie/core/Links.hpp"

namespace drugie::core {

namespace {
constexpr std::string_view kOpen = "[[obj:";
constexpr std::string_view kClose = "]]";
}  // namespace

std::vector<LinkSpan> findLinks(std::string_view text) {
    std::vector<LinkSpan> out;
    std::size_t pos = 0;
    while ((pos = text.find(kOpen, pos)) != std::string_view::npos) {
        const std::size_t close = text.find(kClose, pos + kOpen.size());
        if (close == std::string_view::npos) break;
        std::string_view inner = text.substr(pos + kOpen.size(), close - pos - kOpen.size());
        // A nested "[[" means this opener was stray; resume scanning after it.
        if (inner.find("[[") != std::string_view::npos) {
            pos += 2;
            continue;
        }
        std::string_view id = inner;
        std::string_view label;
        if (auto bar = inner.find('|'); bar != std::string_view::npos) {
            id = inner.substr(0, bar);
            label = inner.substr(bar + 1);
        }
        ObjectId target(id);
        if (isValidId(target)) {
            out.push_back(LinkSpan{pos, close + kClose.size(), std::move(target), std::string(label)});
            pos = close + kClose.size();
        } else {
            pos += 2;
        }
    }
    return out;
}

std::string makeLink(const ObjectId& target, std::string_view label) {
    std::string clean;
    clean.reserve(label.size());
    for (char c : label) {
        if (c == '|' || c == ']' || c == '[' || c == '\n') continue;
        clean.push_back(c);
    }
    std::string out(kOpen);
    out += target;
    if (!clean.empty()) {
        out += '|';
        out += clean;
    }
    out += kClose;
    return out;
}

std::string insertLink(std::string_view text, std::size_t pos, const ObjectId& target, std::string_view label) {
    if (pos > text.size()) pos = text.size();
    // Do not split a UTF-8 sequence: step back over continuation bytes.
    while (pos > 0 && pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) --pos;
    std::string out(text.substr(0, pos));
    out += makeLink(target, label);
    out += text.substr(pos);
    return out;
}

std::vector<TextSegment> splitLinks(std::string_view text) {
    std::vector<TextSegment> out;
    std::size_t cursor = 0;
    for (const LinkSpan& link : findLinks(text)) {
        if (link.begin > cursor) out.push_back({std::string(text.substr(cursor, link.begin - cursor)), std::nullopt});
        out.push_back({link.label, link.target});
        cursor = link.end;
    }
    if (cursor < text.size()) out.push_back({std::string(text.substr(cursor)), std::nullopt});
    return out;
}

namespace {
template <typename Pred>
std::string unlinkIf(std::string_view text, std::string_view replacement, Pred pred) {
    std::string out;
    std::size_t pos = 0, index = 0;
    for (const LinkSpan& l : findLinks(text)) {
        if (pred(l, index++)) {
            out.append(text.substr(pos, l.begin - pos));
            if (replacement.empty()) out += l.label;
            else out += replacement;
            pos = l.end;
        }
    }
    out.append(text.substr(pos));
    return out;
}
}  // namespace

std::string unlink(std::string_view text, const ObjectId& target, std::string_view replacement) {
    return unlinkIf(text, replacement, [&](const LinkSpan& l, std::size_t) { return l.target == target; });
}

std::string retarget(std::string_view text, const ObjectId& from, const ObjectId& to) {
    std::string out;
    std::size_t pos = 0;
    for (const LinkSpan& l : findLinks(text)) {
        if (l.target != from) continue;
        out.append(text.substr(pos, l.begin - pos));
        out += makeLink(to, l.label);
        pos = l.end;
    }
    out.append(text.substr(pos));
    return out;
}

std::string unlinkAt(std::string_view text, std::size_t linkIndex, std::string_view replacement) {
    return unlinkIf(text, replacement, [&](const LinkSpan&, std::size_t i) { return i == linkIndex; });
}

}  // namespace drugie::core
