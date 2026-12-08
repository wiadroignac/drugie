#include "drugie/core/ObjectKind.hpp"

namespace drugie::core {

std::string_view kindToString(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "task";
        case ObjectKind::TaskList: return "list";
        case ObjectKind::Calendar: return "calendar";
        case ObjectKind::MindMap: return "mindmap";
        case ObjectKind::MindNode: return "mindnode";
        case ObjectKind::Note: return "note";
        case ObjectKind::Agenda: return "agenda";
        case ObjectKind::Timeline: return "timeline";
        case ObjectKind::Day: return "day";
        case ObjectKind::Event: return "event";
        case ObjectKind::Timetable: return "timetable";
    }
    return "task";
}

std::optional<ObjectKind> kindFromString(std::string_view s) {
    if (s == "week") return ObjectKind::Timeline;  // 0.5: the week calendar became the timeline
    for (ObjectKind k : kAllKinds) {
        if (kindToString(k) == s) return k;
    }
    return std::nullopt;
}

std::string_view kindDisplayName(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "Zadanie";
        case ObjectKind::TaskList: return "Lista";
        case ObjectKind::Calendar: return "Kalendarz";
        case ObjectKind::MindMap: return "Mapa myśli";
        case ObjectKind::MindNode: return "Myśl";
        case ObjectKind::Note: return "Notatka";
        case ObjectKind::Agenda: return "Terminy";
        case ObjectKind::Timeline: return "Oś czasu";
        case ObjectKind::Day: return "Dzień";
        case ObjectKind::Event: return "Wydarzenie";
        case ObjectKind::Timetable: return "Rozkład zajęć";
    }
    return "?";
}

}  // namespace drugie::core
