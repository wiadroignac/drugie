#pragma once
// The single source of truth for "what may contain what".
//
//   Task      -> TaskList, Calendar, MindMap, Note, Task, Agenda (widgets on its canvas);
//                the root also holds the Week
//   TaskList  -> Task
//   Calendar  -> Task
//   MindMap   -> MindNode, Note
//   MindNode  -> MindNode, Note         (a branch or a leaf; never TaskList / Calendar / Task)
//   Note      -> (leaf)
//   Agenda    -> (leaf; a view of its neighbours' dated items)
//   Week      -> Day                   (the only week is a child of the root)
//   Day       -> Event, TaskList, Calendar, MindMap, Note, Task, Agenda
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
// Kinds a user creates (the week and its days come into being on their own).
bool isCreatable(ObjectKind kind);
// allowedChildren(parent) that a user creates (the "create" sheet).
std::vector<ObjectKind> creatableChildren(ObjectKind parent);
std::span<const ObjectKind> allowedChildren(ObjectKind parent);

// References / links may point from any object to any other object.
bool canReference(ObjectKind from, ObjectKind to);

// Kind-specific fields.
bool supportsSchedule(ObjectKind kind);   // Task, Event, Day (its date)
bool supportsDone(ObjectKind kind);       // Task
bool supportsPosition(ObjectKind kind);   // everything but MindNode (position on a canvas)
bool supportsConnections(ObjectKind kind);// MindMap (edges between its nodes)
bool supportsSelection(ObjectKind kind);  // Agenda, Calendar (Object::selection)
// Objects whose main view is a canvas with their own description card on it.
bool hasCanvas(ObjectKind kind);           // Task, MindMap, MindNode, Day
// Kind changes Document::moveAs allows (MindMap <-> MindNode).
bool canChangeKind(ObjectKind from, ObjectKind to);

// The kind the root object always has.
inline constexpr ObjectKind kRootKind = ObjectKind::Task;

}  // namespace drugie::core
