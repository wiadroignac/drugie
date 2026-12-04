#include "drugie/app/Theme.hpp"

namespace drugie::app::theme {

using core::ObjectKind;

Color kindColor(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return Color::rgb(0x3B6FD8);
        case ObjectKind::TaskList: return Color::rgb(0x2E9E6B);
        case ObjectKind::Calendar: return Color::rgb(0xE08A2E);
        case ObjectKind::MindMap: return Color::rgb(0x8B5CF6);
        case ObjectKind::MindNode: return Color::rgb(0xD9467A);
        case ObjectKind::Note: return Color::rgb(0xB8901A);
    }
    return kAccent;
}

std::string_view kindGlyph(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "Z";
        case ObjectKind::TaskList: return "L";
        case ObjectKind::Calendar: return "K";
        case ObjectKind::MindMap: return "M";
        case ObjectKind::MindNode: return "m";
        case ObjectKind::Note: return "N";
    }
    return "?";
}

std::string_view kindDescription(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "Pojedyncza rzecz do zrobienia";
        case ObjectKind::TaskList: return "Kafelki zadań bez terminu";
        case ObjectKind::Calendar: return "Zadania osadzone w czasie";
        case ObjectKind::MindMap: return "Swobodne myśli i powiązania";
        case ObjectKind::MindNode: return "Pojedyncza myśl";
        case ObjectKind::Note: return "Tekst powiązany z zadaniem lub myślą";
    }
    return "";
}

std::string_view defaultTitle(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "Nowe zadanie";
        case ObjectKind::TaskList: return "Nowa lista";
        case ObjectKind::Calendar: return "Nowy kalendarz";
        case ObjectKind::MindMap: return "Nowa mapa myśli";
        case ObjectKind::MindNode: return "Nowa myśl";
        case ObjectKind::Note: return "Nowa notatka";
    }
    return "Nowy obiekt";
}

std::string elementCount(std::size_t n) {
    const char* word = "elementów";
    if (n == 1) {
        word = "element";
    } else {
        const std::size_t last = n % 10, lastTwo = n % 100;
        if (last >= 2 && last <= 4 && !(lastTwo >= 12 && lastTwo <= 14)) word = "elementy";
    }
    return std::to_string(n) + " " + word;
}

}  // namespace drugie::app::theme
