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
    }
    return "task";
}

std::optional<ObjectKind> kindFromString(std::string_view s) {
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
    }
    return "?";
}

}  // namespace drugie::core
