#include "drugie/core/NestingRules.hpp"

#include <algorithm>

namespace drugie::core {

namespace {
// A task's canvas also holds other tasks ("zadania równorzędne" under a
// super-task, see Document::wrapInTask).
// The root also holds the timeline (Document::ensureTimeline; never created by hand).
constexpr ObjectKind kTaskChildren[] = {ObjectKind::TaskList, ObjectKind::Calendar, ObjectKind::MindMap,
                                        ObjectKind::Note, ObjectKind::Task, ObjectKind::Agenda, ObjectKind::Timeline};
// The timeline: everything a task's canvas holds, side by side, and events.
constexpr ObjectKind kTimelineChildren[] = {ObjectKind::Task,    ObjectKind::Note,   ObjectKind::TaskList,
                                            ObjectKind::Calendar, ObjectKind::MindMap, ObjectKind::Agenda,
                                            ObjectKind::Event, ObjectKind::Timetable};
// A timetable's cycle: events and tasks at times within it.
constexpr ObjectKind kTimetableChildren[] = {ObjectKind::Event, ObjectKind::Task};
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
        case ObjectKind::Timeline: return kTimelineChildren;
        case ObjectKind::Timetable: return kTimetableChildren;
        case ObjectKind::Day:  // legacy: emptied on load
        case ObjectKind::Note:
        case ObjectKind::Agenda:
        case ObjectKind::Event: return {};
    }
    return {};
}

bool isCreatable(ObjectKind kind) { return kind != ObjectKind::Timeline && kind != ObjectKind::Day; }

std::vector<ObjectKind> creatableChildren(ObjectKind parent) {
    std::vector<ObjectKind> out;
    for (ObjectKind k : allowedChildren(parent))
        if (isCreatable(k)) out.push_back(k);
    return out;
}

bool canContain(ObjectKind parent, ObjectKind child) {
    auto allowed = allowedChildren(parent);
    return std::find(allowed.begin(), allowed.end(), child) != allowed.end();
}

bool canReference(ObjectKind, ObjectKind) { return true; }

bool supportsSchedule(ObjectKind kind) { return kind == ObjectKind::Task || kind == ObjectKind::Event; }
bool supportsDone(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task:
        case ObjectKind::Note:
        case ObjectKind::Calendar:
        case ObjectKind::MindMap:
        case ObjectKind::Agenda: return true;
        default: return false;  // a list counts as done when all its tasks are (core::countsAsDone)
    }
}
bool supportsAnchor(ObjectKind kind) {
    return supportsDone(kind) || kind == ObjectKind::TaskList || kind == ObjectKind::Timetable;  // a timetable: its start day
}
bool supportsPosition(ObjectKind kind) {
    // Widgets laid out on a 2D canvas (a task's, or notes around a thought).
    return kind != ObjectKind::MindNode && kind != ObjectKind::Timeline && kind != ObjectKind::Day &&
           kind != ObjectKind::Event;
}
bool hasCanvas(ObjectKind kind) {
    return kind == ObjectKind::Task || kind == ObjectKind::MindMap || kind == ObjectKind::MindNode;
}
bool supportsSelection(ObjectKind kind) {
    return kind == ObjectKind::Agenda || kind == ObjectKind::Calendar || kind == ObjectKind::Timeline;
}
bool canChangeKind(ObjectKind from, ObjectKind to) {
    // A map attached to another becomes a thought, a thought detached becomes a map.
    const auto mind = [](ObjectKind k) { return k == ObjectKind::MindMap || k == ObjectKind::MindNode; };
    return from == to || (mind(from) && mind(to));
}
bool supportsConnections(ObjectKind kind) { return kind == ObjectKind::MindMap; }

}  // namespace drugie::core
