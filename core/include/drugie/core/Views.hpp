#pragma once
// Read-only views across the tree: what a calendar, an agenda ("lista
// terminów") or a day of the week shows besides its own children.

#include <vector>

#include "drugie/core/Document.hpp"

namespace drugie::core {

// A calendar C is above calendar D when C's parent is a strict ancestor of
// D's parent: C lies on a canvas higher up D's path (calendars side by side
// on one canvas are neither). A calendar shows the tasks of every calendar
// above it, and of the calendars below it that it has chosen
// (Object::selection).
std::vector<ObjectId> calendarsAbove(const Document& doc, const ObjectId& calendar);
std::vector<ObjectId> calendarsBelow(const Document& doc, const ObjectId& calendar);
// Its own tasks, then those of the calendars above it and of the chosen ones
// below it (each task once).
std::vector<const Object*> calendarTasks(const Document& doc, const ObjectId& calendar);

// Neighbours an agenda may draw from: the other children of its parent
// (agendas aside). Each is a source unless left out in Object::selection.
std::vector<ObjectId> agendaCandidates(const Document& doc, const ObjectId& agenda);
bool agendaUses(const Object& agenda, const ObjectId& candidate);
// Dated tasks and events anywhere inside the sources (the sources included),
// chronologically. A done task leaves once its time has passed; an event once
// it has ended. Nothing inside a done task is collected (an agenda placed
// inside that task does not reach it as a source, so it still lists them).
std::vector<const Object*> agendaItems(const Document& doc, const ObjectId& agenda, TimeMs now);

// The week calendar's day starting at local midnight `dayStart`, if it exists yet.
const Object* dayOf(const Document& doc, TimeMs dayStart);
// Local midnight after `dayStart` (a day is 23-25 h around DST changes).
TimeMs nextMidnight(TimeMs dayStart);

// Tasks dated on local day [dayStart, next midnight), wherever they are.
std::vector<const Object*> tasksOnDay(const Document& doc, TimeMs dayStart);

}  // namespace drugie::core
