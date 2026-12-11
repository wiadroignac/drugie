#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "drugie/core/Id.hpp"
#include "drugie/core/ObjectKind.hpp"

namespace drugie::core {

using TimeMs = std::int64_t;  // Unix time in milliseconds, UTC

inline constexpr int kDefaultDayStartHour = 4;

struct Schedule {
    TimeMs startMs = 0;
    TimeMs endMs = 0;
    bool allDay = false;
    bool operator==(const Schedule&) const = default;
};

struct Position {
    float x = 0.f;
    float y = 0.f;
    bool operator==(const Position&) const = default;
};

struct Size {
    float w = 0.f;
    float h = 0.f;
    bool operator==(const Size&) const = default;
};

struct Connection {
    ObjectId from;
    ObjectId to;
    bool operator==(const Connection&) const = default;
};

// The one unified object type. Which fields are meaningful depends on `kind`
// (see NestingRules.hpp: supportsSchedule / supportsPosition / ...).
// Objects are only mutated through Document, which enforces the rules.
struct Object {
    ObjectId id;
    ObjectKind kind = ObjectKind::Task;

    // Tree structure. `children` order is the user-visible order
    // (e.g. tile order on a list, changed with drag-and-drop).
    ObjectId parent;                 // empty for root
    std::vector<ObjectId> children;

    std::string title;
    // Free text (description of a task, content of a note, text of a thought).
    // May contain inline links to other objects: [[obj:<id>|label]] (see Links.hpp).
    std::string body;

    // Explicit references ("wspomnienia") to other objects, independent of the
    // tree. This is how a thought points at tasks, lists or calendars.
    std::vector<ObjectId> refs;

    // Kind-specific data.
    bool done = false;                        // Task; on the timeline also Note, list, calendar, map, agenda
    TimeMs doneMs = 0;                        // when it was marked done (0: not done, or unknown)
    std::optional<Schedule> schedule;         // Task (required inside a Calendar)
    std::optional<Position> position;         // widgets on a canvas (list, calendar, map, note, task)
    std::optional<Position> descPosition;     // Task / MindMap / MindNode: its own description card on its canvas
    std::optional<Size> size;                 // Note: its widget's size on a canvas (none: fits the text)
    int rowLimit = 0;                         // TaskList: rows shown on a canvas before it scrolls (0 = default)
    int weeks = 0;                            // Calendar: weeks shown by the mini calendar (0 = default)
    std::vector<Connection> connections;      // MindMap: edges between its child nodes
    // Agenda: neighbours (its parent's children) left out of it; everything
    // else next to it, also added later, is a source. Calendar: calendars
    // below it (see Views.hpp) whose tasks it shows too.
    std::vector<ObjectId> selection;
    int fadeHours = 0;                        // Timeline: hours until the past leaves it (0 = 24, never)
    int dayStartHour = kDefaultDayStartHour;  // Timeline: the hour a new day begins (4:00 by default)
    // An element on the timeline (not an event) without a deadline: when it was placed there.
    // From that day on it moves along with the present until it is done
    // (0: since it was created). See Views.hpp, timelinePlaces.
    TimeMs anchorMs = 0;
    // Timetable: its cycle in days (0 = 7), and the stretches of days it is
    // called off, each [from, to) (sorted, apart). Its start day is anchorMs;
    // whether it shows on the timeline is the timeline's `selection`. Its
    // events' and tasks' schedules are relative to the cycle's start
    // (day index * kDayMs + time of day).
    int cycleDays = 0;
    std::vector<std::pair<TimeMs, TimeMs>> pauses;
    // Task of a timetable: the occurrences (their real start) ticked off.
    std::vector<TimeMs> doneOccurrences;

    // Sync metadata. `rev` grows with every change; `updatedMs` + `updatedBy`
    // allow last-writer-wins merging between devices. Deleted objects stay as
    // tombstones so a deletion can propagate to the other device.
    TimeMs createdMs = 0;
    TimeMs updatedMs = 0;
    std::uint64_t rev = 0;
    std::string updatedBy;  // device id
    bool deleted = false;
};

}  // namespace drugie::core
