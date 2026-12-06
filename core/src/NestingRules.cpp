#include "drugie/core/NestingRules.hpp"

#include <algorithm>

namespace drugie::core {

namespace {
constexpr ObjectKind kTaskChildren[] = {ObjectKind::TaskList, ObjectKind::Calendar, ObjectKind::MindMap,
                                        ObjectKind::Note};
constexpr ObjectKind kContainerChildren[] = {ObjectKind::Task};
constexpr ObjectKind kMindMapChildren[] = {ObjectKind::MindNode};
// A thought is either a branch point (more thoughts) or a leaf; besides
// sub-thoughts it holds any number of notes, like a task does.
constexpr ObjectKind kMindNodeChildren[] = {ObjectKind::MindNode, ObjectKind::Note};
}  // namespace

std::span<const ObjectKind> allowedChildren(ObjectKind parent) {
    switch (parent) {
        case ObjectKind::Task: return kTaskChildren;
        case ObjectKind::TaskList:
        case ObjectKind::Calendar: return kContainerChildren;
        case ObjectKind::MindMap: return kMindMapChildren;
        case ObjectKind::MindNode: return kMindNodeChildren;
        case ObjectKind::Note: return {};
    }
    return {};
}

bool canContain(ObjectKind parent, ObjectKind child) {
    auto allowed = allowedChildren(parent);
    return std::find(allowed.begin(), allowed.end(), child) != allowed.end();
}

bool canReference(ObjectKind, ObjectKind) { return true; }

bool supportsSchedule(ObjectKind kind) { return kind == ObjectKind::Task; }
bool supportsDone(ObjectKind kind) { return kind == ObjectKind::Task; }
bool supportsPosition(ObjectKind kind) {
    // Widgets laid out on a task's 2D canvas.
    return kind == ObjectKind::TaskList || kind == ObjectKind::Calendar || kind == ObjectKind::MindMap ||
           kind == ObjectKind::Note;
}
bool supportsConnections(ObjectKind kind) { return kind == ObjectKind::MindMap; }

}  // namespace drugie::core
