#include "drugie/app/DemoData.hpp"

#include "drugie/core/Links.hpp"
#include "drugie/core/Time.hpp"

namespace drugie::app {

using core::ObjectKind;

void seedDemoData(core::Document& doc) {
    // Everything sits in tasks on the timeline (there is no general task).
    const auto timeline = doc.ensureTimeline().value();
    const auto root = doc.create(timeline, ObjectKind::Task, "Dom i projekty").value();
    auto list = doc.create(root, ObjectKind::TaskList, "Na ten tydzień").value();
    auto shop = doc.create(list, ObjectKind::Task, "Zakupy").value();
    (void)doc.create(list, ObjectKind::Task, "Oddać książki do biblioteki");
    (void)doc.create(list, ObjectKind::Task, "Zadzwonić do hydraulika");
    auto done = doc.create(list, ObjectKind::Task, "Umówić przegląd roweru").value();
    (void)doc.setDone(done, true);
    auto shopList = doc.create(shop, ObjectKind::TaskList, "Produkty").value();
    (void)doc.create(shopList, ObjectKind::Task, "Mleko");
    (void)doc.create(shopList, ObjectKind::Task, "Chleb");

    auto later = doc.create(root, ObjectKind::TaskList, "Kiedyś").value();
    (void)doc.create(later, ObjectKind::Task, "Nauczyć się szydełkować");
    (void)doc.create(later, ObjectKind::Task, "Pomalować balkon");

    auto cal = doc.create(root, ObjectKind::Calendar, "Kalendarz").value();
    const auto today = core::startOfLocalDay(doc.now());
    auto event = [&](const char* title, int dayOffset, int hour) {
        auto id = doc.create(cal, ObjectKind::Task, title).value();
        const auto start = today + dayOffset * core::kDayMs + hour * core::kHourMs;
        (void)doc.setSchedule(id, core::Schedule{start, start + core::kHourMs, false});
        return id;
    };
    (void)event("Spotkanie projektowe", 1, 10);
    (void)event("Dentysta", 3, 16);
    (void)event("Urodziny Oli", 6, 18);
    (void)event("Przegląd tygodnia", 0, 19);

    auto map = doc.create(root, ObjectKind::MindMap, "Pomysły na aplikację").value();
    auto sync = doc.create(map, ObjectKind::MindNode, "Synchronizacja").value();
    (void)doc.create(sync, ObjectKind::MindNode, "Format JSON");
    (void)doc.create(sync, ObjectKind::MindNode, "Konflikty zmian");
    auto calIdea = doc.create(map, ObjectKind::MindNode, "Widok kalendarza").value();
    (void)doc.addReference(calIdea, cal);
    (void)doc.create(calIdea, ObjectKind::MindNode, "Przeciąganie wydarzeń");
    auto fractal = doc.create(map, ObjectKind::MindNode, "Mapa myśli").value();
    auto f1 = doc.create(fractal, ObjectKind::MindNode, "Fraktal").value();
    (void)doc.create(f1, ObjectKind::MindNode, "Skala zbieżna");
    (void)doc.create(f1, ObjectKind::MindNode, "Równe kąty");
    (void)doc.create(fractal, ObjectKind::MindNode, "Notatki w myślach");
    (void)doc.create(fractal, ObjectKind::MindNode, "Linki");
    auto idea = doc.create(fractal, ObjectKind::Note, "Dlaczego fraktal?").value();
    (void)doc.setBody(idea, "Każda myśl ma swoje odgałęzienia, a cały obraz zawsze mieści się na ekranie.");
    (void)doc.create(map, ObjectKind::MindNode, "Wersja na komputer");

    (void)doc.create(root, ObjectKind::Agenda, "Nadchodzące terminy");

    auto note = doc.create(root, ObjectKind::Note, "Jak korzystać").value();
    (void)doc.setBody(note,
                      // One line per paragraph: the longest line fills the note's width.
                      "Przytrzymaj i przeciągnij,\n"
                      "aby przenieść coś do środka.\n"
                      "Kwadrat na pasku: wyjmij.\n"
                      "Czerwony pasek: usuń.\n"
                      "Róg notatki: zmień rozmiar.\n"
                      "Linki: " +
                          core::makeLink(list, "lista") + ", " + core::makeLink(map, "mapa"));
    (void)doc.setBody(root, "Zadanie to kanwa, na której układasz listy, kalendarze, mapy myśli i notatki. "
                            "Bez terminu idzie na osi czasu razem z teraźniejszością.");

    auto howTo = doc.create(timeline, ObjectKind::Note, "Oś czasu").value();
    (void)doc.setBody(howTo, "Po prawej od osi: dodaj zadanie lub notatkę.\n"
                             "Po lewej: wydarzenie.\n"
                             "Przytrzymaj kartę, by ją przesunąć.");
    (void)doc.create(timeline, ObjectKind::Task, "Zrobić pranie");
}

}  // namespace drugie::app
