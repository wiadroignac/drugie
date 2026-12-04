#include "drugie/core/NestingRules.hpp"

#include <algorithm>

namespace drugie::core {

namespace {
constexpr ObjectKind kTaskChildren[] = {ObjectKind::TaskList, ObjectKind::Calendar, ObjectKind::MindMap,
                                        ObjectKind::Note};
constexpr ObjectKind kContainerChildren[] = {ObjectKind::Task};
constexpr ObjectKind kMindMapChildren[] = {ObjectKind::MindNode};
constexpr ObjectKind kMindNodeChildren[] = {ObjectKind::MindMap, ObjectKind::Note};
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
bool supportsPosition(ObjectKind kind) { return kind == ObjectKind::MindNode; }
bool supportsConnections(ObjectKind kind) { return kind == ObjectKind::MindMap; }

}  // namespace drugie::core
