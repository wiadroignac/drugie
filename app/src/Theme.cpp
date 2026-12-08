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
        case ObjectKind::Agenda: return Color::rgb(0x0E8F9E);
        case ObjectKind::Timeline: return kPresent;
        case ObjectKind::Day: return Color::rgb(0xE08A2E);
        case ObjectKind::Event: return Color::rgb(0x3B6FD8);
        case ObjectKind::Timetable: return Color::rgb(0x7A5AF8);
    }
    return kAccent;
}

std::string_view kindDescription(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Task: return "Pojedyncza rzecz do zrobienia";
        case ObjectKind::TaskList: return "Kafelki zadań bez terminu";
        case ObjectKind::Calendar: return "Zadania osadzone w czasie";
        case ObjectKind::MindMap: return "Fraktal odgałęziających się myśli";
        case ObjectKind::MindNode: return "Odgałęzienie myśli";
        case ObjectKind::Note: return "Tekst z linkami do innych obiektów";
        case ObjectKind::Agenda: return "Nadchodzące terminy elementów obok";
        case ObjectKind::Timeline: return "Ciągła oś godzin przez wszystkie dni";
        case ObjectKind::Day: return "Dzień (dawny tydzień)";
        case ObjectKind::Event: return "Wpis na osi czasu, z opisem";
        case ObjectKind::Timetable: return "Powtarzalny rozkład wydarzeń i zadań";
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
        case ObjectKind::Agenda: return "Nadchodzące terminy";
        case ObjectKind::Timeline: return "Oś czasu";
        case ObjectKind::Day: return "Dzień";
        case ObjectKind::Event: return "Nowe wydarzenie";
        case ObjectKind::Timetable: return "Nowy rozkład";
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

namespace {
template <std::size_t N>
std::string_view pick(const std::string_view (&names)[N], int i) {
    return i >= 0 && i < static_cast<int>(N) ? names[i] : std::string_view{};
}
}  // namespace

std::string_view monthName(int month) {
    static constexpr std::string_view k[] = {"styczeń", "luty",     "marzec",   "kwiecień", "maj",      "czerwiec",
                                             "lipiec",  "sierpień", "wrzesień", "październik", "listopad", "grudzień"};
    return pick(k, month - 1);
}

std::string_view monthGenitive(int month) {
    static constexpr std::string_view k[] = {"stycznia", "lutego",   "marca",     "kwietnia",     "maja",      "czerwca",
                                             "lipca",    "sierpnia", "września", "października", "listopada", "grudnia"};
    return pick(k, month - 1);
}

std::string_view weekdayShort(int weekday) {
    static constexpr std::string_view k[] = {"Pn", "Wt", "Śr", "Cz", "Pt", "So", "Nd"};
    return pick(k, weekday);
}

std::string_view weekdayName(int weekday) {
    static constexpr std::string_view k[] = {"poniedziałek", "wtorek", "środa", "czwartek",
                                             "piątek",       "sobota", "niedziela"};
    return pick(k, weekday);
}

}  // namespace drugie::app::theme
