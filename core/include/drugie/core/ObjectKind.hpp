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
    Week,      // kalendarz tygodniowy: the only one, a child of the root (created on demand)
    Day,       // dzień tygodnia: a canvas like a task's, with the hour axis instead of the description card
    Event,     // wydarzenie: a dated entry of a day, only a description page
};

inline constexpr ObjectKind kAllKinds[] = {
    ObjectKind::Task, ObjectKind::TaskList, ObjectKind::Calendar,
    ObjectKind::MindMap, ObjectKind::MindNode, ObjectKind::Note,
    ObjectKind::Agenda, ObjectKind::Week, ObjectKind::Day, ObjectKind::Event,
};

// Stable identifier used in the file format. Never change existing values.
std::string_view kindToString(ObjectKind kind);
std::optional<ObjectKind> kindFromString(std::string_view s);

// Human readable (Polish) name, e.g. for the "create" sheet.
std::string_view kindDisplayName(ObjectKind kind);

}  // namespace drugie::core
