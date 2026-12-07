#pragma once
// Universal inline links inside an object's body text.
//
// Syntax:   [[obj:<id>]]            or   [[obj:<id>|Visible label]]
//
// The id is the stable ObjectId, so links survive renames and moves and stay
// valid after syncing to another device. The label is only a display hint;
// the UI should prefer the target's current title when the target exists.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "drugie/core/Id.hpp"

namespace drugie::core {

struct LinkSpan {
    std::size_t begin = 0;  // byte offset of "[[" in the text
    std::size_t end = 0;    // byte offset just past "]]"
    ObjectId target;
    std::string label;      // may be empty
};

std::vector<LinkSpan> findLinks(std::string_view text);

// Builds "[[obj:id|label]]"; characters that would break the syntax are removed from the label.
std::string makeLink(const ObjectId& target, std::string_view label = {});

// Inserts a link at byte offset `pos` (clamped to text size, moved back to a UTF-8 boundary).
std::string insertLink(std::string_view text, std::size_t pos, const ObjectId& target, std::string_view label = {});

// Replaces every link to `target` with plain text: `replacement` (normally the
// target's title, which is what the link displays) or, if that is empty, the
// link's stored label.
std::string unlink(std::string_view text, const ObjectId& target, std::string_view replacement = {});

// Points every link to `from` at `to` instead (labels kept).
std::string retarget(std::string_view text, const ObjectId& from, const ObjectId& to);

// Same as unlink for one link, chosen by its index among findLinks(text).
std::string unlinkAt(std::string_view text, std::size_t linkIndex, std::string_view replacement = {});

// Text split into plain runs and link runs, for rendering.
struct TextSegment {
    std::string text;               // plain text, or the link's label
    std::optional<ObjectId> link;   // set for link segments
};
std::vector<TextSegment> splitLinks(std::string_view text);

}  // namespace drugie::core
