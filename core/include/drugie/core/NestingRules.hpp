#pragma once
// The single source of truth for "what may contain what".
//
//   Task      -> TaskList, Calendar, MindMap, Note, Task, Agenda (widgets on its canvas);
//                the root also holds the Timeline
//   TaskList  -> Task
//   Calendar  -> Task
//   MindMap   -> MindNode, Note
//   MindNode  -> MindNode, Note         (a branch or a leaf; never TaskList / Calendar / Task)
//   Note      -> (leaf)
//   Agenda    -> (leaf; a view of its neighbours' dated items)
//   Timeline  -> Task, Note, TaskList, Calendar, MindMap, Agenda, Event, Timetable
//                                      (the only one is a child of the root, which
//                                       holds nothing else)
//   Timetable -> Event, Task           (times relative to its cycle)
//   Day       -> (legacy, emptied on load)
//   Event     -> (leaf)
//
// Because MindMap only holds MindNodes and MindNode never holds task
// structures, a mind-map subtree can never contain tasks, at any depth.
// Mind nodes point at tasks only through references (Object::refs) or
// inline links in their body.

#include <span>
#include <vector>

#include "drugie/core/ObjectKind.hpp"

namespace drugie::core {

bool canContain(ObjectKind parent, ObjectKind child);
// Kinds a user creates (the timeline comes into being on its own).
bool isCreatable(ObjectKind kind);
// allowedChildren(parent) that a user creates (the "create" sheet).
std::vector<ObjectKind> creatableChildren(ObjectKind parent);
std::span<const ObjectKind> allowedChildren(ObjectKind parent);

// References / links may point from any object to any other object.
bool canReference(ObjectKind from, ObjectKind to);

// Kind-specific fields.
bool supportsSchedule(ObjectKind kind);   // Task, Event
// Task, and on the timeline also Note, Calendar, MindMap, Agenda: ticked off
// like a task without a deadline (thoughts and events never; a list counts as
// done when all its tasks are, see core::countsAsDone).
bool supportsDone(ObjectKind kind);
bool supportsAnchor(ObjectKind kind);     // those and TaskList (Object::anchorMs)
bool supportsPosition(ObjectKind kind);   // everything but MindNode (position on a canvas)
bool supportsConnections(ObjectKind kind);// MindMap (edges between its nodes)
bool supportsSelection(ObjectKind kind);  // Agenda, Calendar, Timeline (its active timetables)
// Objects whose main view is a canvas with their own description card on it.
bool hasCanvas(ObjectKind kind);           // Task, MindMap, MindNode
// Kind changes Document::moveAs allows (MindMap <-> MindNode).
bool canChangeKind(ObjectKind from, ObjectKind to);

// The kind the root object always has.
inline constexpr ObjectKind kRootKind = ObjectKind::Task;

}  // namespace drugie::core
