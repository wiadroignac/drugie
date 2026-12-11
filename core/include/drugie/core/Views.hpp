#pragma once
// Read-only views across the tree: what a calendar, an agenda ("lista
// terminów") or the timeline shows besides its own children.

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

// Done or not: a list counts as done when it has tasks and all are done
// (it is never ticked off itself); anything else by its own `done`. `doneTime`:
// when (a list: when its last task was ticked off).
bool countsAsDone(const Document& doc, const Object& o);
TimeMs doneTime(const Document& doc, const Object& o);

// Undone tasks anywhere inside `id` (not inside anything done, nor a
// timetable), in tree order: what ticking `id` off would leave behind.
std::vector<const Object*> undoneTasksInside(const Document& doc, const ObjectId& id);

// Every deadline in the document, chronologically: dated tasks (overdue ones
// too, until done; done ones until their time passes) and events until they
// end. Nothing inside anything done; a dated task shown only from its display
// start (Object::anchorMs) on.
std::vector<const Object*> deadlines(const Document& doc, TimeMs now);

// ---- timetables (rozkłady zajęć) ----------------------------------------------
// A timetable is a cycle of `cycleDaysOf` days starting on its start day (its
// anchor, else the day it was made); its events' and tasks' schedules are
// relative to the cycle (day index * kDayMs + time of day). Active ones (the
// timeline's selection) repeat on the timeline from their start day on,
// except on the days it is called off (Object::pauses).
int cycleDaysOf(const Object& timetable);
TimeMs timetableStart(const Object& timetable);  // local midnight
TimeMs timetableTime(TimeMs cycleStart, TimeMs relative);  // real time in the cycle starting then
bool isTimetableActive(const Document& doc, const ObjectId& timetable);
struct Occurrence {
    const Object* item = nullptr;  // the timetable's event or task
    const Object* timetable = nullptr;
    TimeMs start = 0, end = 0;
    bool done = false;  // a task: this occurrence ticked off
};
// Occurrences of the active timetables overlapping [from, to), by start.
std::vector<Occurrence> timetableOccurrences(const Document& doc, TimeMs from, TimeMs to);

// Local midnight after `dayStart` (a day is 23-25 h around DST changes).
TimeMs nextMidnight(TimeMs dayStart);

// ---- the timeline (oś czasu) -------------------------------------------------
// Its days run from `hour` o'clock to the same hour the next day
// (Timeline::dayStartHour, 4:00 by default): the day holding `t`, the next one.
TimeMs timelineDayStart(TimeMs t, int hour);
TimeMs timelineNextDay(TimeMs dayStart, int hour);
int dayStartHourOf(const Document& doc);  // the timeline's, or the default

// Where an element stands on the timeline (a task, note, list, calendar,
// mind map or agenda; events have their own place). The present runs from now to
// the end of today; the past and the future lie around it.
//  - Without a deadline (the elements on the timeline, from
//    Object::anchorMs or their creation): from the day it was placed on it moves along
//    with the present until it is done, then stays where it was ticked off.
//    Placed on a later day it waits there (at its anchor) until that day.
//  - With a deadline hour: on the axis at that hour. When the hour passes
//    undone it comes off the axis and moves with the present, overdue, until
//    it is done (then it stays there).
//  - With a deadline day but no hour: on the axis at that day's end; once the
//    day is over, overdue, moving with the present until done.
// Dated tasks count wherever they are, except inside anything done.
struct TimelinePlace {
    enum class Mode { OnAxis, Following, Waiting, Stopped };
    const Object* object = nullptr;
    Mode mode = Mode::Following;
    TimeMs at = 0;         // where on the timeline it is shown
    bool overdue = false;  // its deadline passed before it was done
};
TimelinePlace timelinePlace(const Document& doc, const Object& o, TimeMs now);
// Everything on the timeline (events aside), by time.
std::vector<TimelinePlace> timelinePlaces(const Document& doc, TimeMs now);

}  // namespace drugie::core
