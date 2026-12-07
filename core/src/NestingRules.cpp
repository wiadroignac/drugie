#include "drugie/core/NestingRules.hpp"

#include <algorithm>

namespace drugie::core {

namespace {
// A task's canvas also holds other tasks ("zadania równorzędne" under a
// super-task, see Document::wrapInTask).
constexpr ObjectKind kTaskChildren[] = {ObjectKind::TaskList, ObjectKind::Calendar, ObjectKind::MindMap,
                                        ObjectKind::Note, ObjectKind::Task};
constexpr ObjectKind kContainerChildren[] = {ObjectKind::Task};
// The map's centre has notes around it, like every thought.
constexpr ObjectKind kMindMapChildren[] = {ObjectKind::MindNode, ObjectKind::Note};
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
    // Widgets laid out on a 2D canvas (a task's, or notes around a thought).
    return kind != ObjectKind::MindNode;
}
bool hasCanvas(ObjectKind kind) {
    return kind == ObjectKind::Task || kind == ObjectKind::MindMap || kind == ObjectKind::MindNode;
}
bool canChangeKind(ObjectKind from, ObjectKind to) {
    // A map attached to another becomes a thought, a thought detached becomes a map.
    const auto mind = [](ObjectKind k) { return k == ObjectKind::MindMap || k == ObjectKind::MindNode; };
    return from == to || (mind(from) && mind(to));
}
bool supportsConnections(ObjectKind kind) { return kind == ObjectKind::MindMap; }

}  // namespace drugie::core
