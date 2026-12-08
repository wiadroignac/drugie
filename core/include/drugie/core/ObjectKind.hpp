#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace drugie::core {

// Every element of the system is an Object of one of these kinds.
enum class ObjectKind : std::uint8_t {
    Task,      // zadanie: tile on a list / in a calendar, and the root screen
    TaskList,  // lista kafelków (undated tasks, manual order)
    Calendar,  // kalendarz (dated tasks)
    MindMap,   // mapa myśli (canvas of MindNodes)
    MindNode,  // węzeł mapy myśli (a single thought)
    Note,      // notatka (text content)
    Agenda,    // lista terminów: dated items of chosen neighbours, chronologically (a view, holds nothing)
    Timeline,  // oś czasu: the start view, the only one, a child of the root (created on demand)
    Day,       // legacy (0.5): a day of the old week calendar; its content moves to the timeline on load
    Event,     // wydarzenie: a dated entry on the timeline, only a description page
    Timetable, // rozkład zajęć: events and tasks of a cycle of days, repeated on the timeline when active
};

inline constexpr ObjectKind kAllKinds[] = {
    ObjectKind::Task, ObjectKind::TaskList, ObjectKind::Calendar,
    ObjectKind::MindMap, ObjectKind::MindNode, ObjectKind::Note,
    ObjectKind::Agenda, ObjectKind::Timeline, ObjectKind::Day, ObjectKind::Event, ObjectKind::Timetable,
};

// Stable identifier used in the file format. Never change existing values.
std::string_view kindToString(ObjectKind kind);
std::optional<ObjectKind> kindFromString(std::string_view s);

// Human readable (Polish) name, e.g. for the "create" sheet.
std::string_view kindDisplayName(ObjectKind kind);

}  // namespace drugie::core
