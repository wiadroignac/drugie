#pragma once
// The single source of truth for "what may contain what".
//
//   Task      -> TaskList, Calendar, MindMap, Note
//   TaskList  -> Task
//   Calendar  -> Task
//   MindMap   -> MindNode
//   MindNode  -> MindNode, Note         (a branch or a leaf; never TaskList / Calendar / Task)
//   Note      -> (leaf)
//
// Because MindMap only holds MindNodes and MindNode never holds task
// structures, a mind-map subtree can never contain tasks, at any depth.
// Mind nodes point at tasks only through references (Object::refs) or
// inline links in their body.

#include <span>

#include "drugie/core/ObjectKind.hpp"

namespace drugie::core {

bool canContain(ObjectKind parent, ObjectKind child);
std::span<const ObjectKind> allowedChildren(ObjectKind parent);

// References / links may point from any object to any other object.
bool canReference(ObjectKind from, ObjectKind to);

// Kind-specific fields.
bool supportsSchedule(ObjectKind kind);   // Task
bool supportsDone(ObjectKind kind);       // Task
bool supportsPosition(ObjectKind kind);   // TaskList, Calendar, MindMap, Note (position on a task canvas)
bool supportsConnections(ObjectKind kind);// MindMap (edges between its nodes)

// The kind the root object always has.
inline constexpr ObjectKind kRootKind = ObjectKind::Task;

}  // namespace drugie::core
