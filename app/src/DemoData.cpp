#include "drugie/app/DemoData.hpp"

#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"

namespace drugie::app {

using core::ObjectKind;

void seedDemoData(core::Document& doc) {
    const auto& root = core::kRootId;
    auto list = doc.create(root, ObjectKind::TaskList, "Na ten tydzień").value();
    auto shop = doc.create(list, ObjectKind::Task, "Zakupy").value();
    (void)doc.create(list, ObjectKind::Task, "Oddać książki do biblioteki");
    auto done = doc.create(list, ObjectKind::Task, "Umówić przegląd roweru").value();
    (void)doc.setDone(done, true);
    auto shopList = doc.create(shop, ObjectKind::TaskList, "Produkty").value();
    (void)doc.create(shopList, ObjectKind::Task, "Mleko");
    (void)doc.create(shopList, ObjectKind::Task, "Chleb");

    auto cal = doc.create(root, ObjectKind::Calendar, "Kalendarz").value();
    auto meeting = doc.create(cal, ObjectKind::Task, "Spotkanie projektowe").value();
    const auto day = core::startOfLocalDay(doc.now()) + core::kDayMs;
    (void)doc.setSchedule(meeting, core::Schedule{day + 10 * core::kHourMs, day + 11 * core::kHourMs, false});

    auto map = doc.create(root, ObjectKind::MindMap, "Pomysły na aplikację").value();
    auto idea = doc.create(map, ObjectKind::MindNode, "Synchronizacja z komputerem").value();
    auto idea2 = doc.create(map, ObjectKind::MindNode, "Widok kalendarza").value();
    (void)doc.connect(map, idea, idea2);
    (void)doc.addReference(idea2, cal);

    auto note = doc.create(root, ObjectKind::Note, "Jak korzystać").value();
    (void)doc.setBody(note,
                      "Każdy kafelek otwiera swój widok wewnętrzny. Przytrzymaj kafelek i przeciągnij, aby zmienić "
                      "kolejność, albo upuść go na czerwonym pasku, aby usunąć. Linki działają tak: " +
                          core::makeLink(list, "lista") + " i " + core::makeLink(map, "mapa") + ".");
    (void)doc.setBody(root, "Ekran startowy to też zadanie. Dodaj w nim listy, kalendarze, mapy myśli i notatki "
                            "przyciskiem +.");
}

}  // namespace drugie::app
