# Architektura „drugie”

Aplikacja do zadań, kalendarzy, map myśli i notatek opartych na jednym,
rekurencyjnym typie obiektu. C++20 + SDL3. Wersja mobilna powstaje pierwsza,
ale kod jest podzielony tak, aby wersja desktopowa używała tych samych warstw.

## Warstwy

```
apps/mobile        punkt wejścia (SDL_MAIN_USE_CALLBACKS)          ── zależy od ↓
platform/sdl3      SDL3: okno, renderer, dotyk/mysz, klawiatura, pliki ── zależy od ↓
app                ekrany, nakładki, nawigacja, przepływy UI       ── zależy od ↓
ui                 geometria, zdarzenia, gesty, abstrakcyjny Renderer   (bez SDL)
core               model danych, reguły zagnieżdżania, linki, JSON       (bez SDL)
```

* **core** nie zna UI ani SDL. Tylko `Document` zmienia obiekty, więc reguły są
  zawsze spełnione. Testy (`tests/`) budują się bez SDL.
* **ui** definiuje interfejs `Renderer` i zdarzenia `PointerEvent` (palec i mysz
  traktowane identycznie), `GestureRecognizer` (tap, przytrzymanie, przeciąganie,
  przewijanie z bezwładnością, szczypanie dwoma palcami), układ tekstu z linkami
  i pozycją kursora (`caretPosition` / `caretOffsetAt`) oraz `TransformRenderer`
  (rysowanie z powiększeniem; pomiary tekstu zostają w jednostkach układu).
* **app** rysuje wyłącznie przez `ui::Renderer` i reaguje na `ui::Gesture`.
  Desktop dostanie tu inny układ (np. dwie kolumny) bez zmian w core.
* **platform/sdl3** jest jedynym miejscem z `#include <SDL3/...>`.

## Model danych

Jeden typ `core::Object` z polem `kind`:

| kind       | co to jest                         | może zawierać (dzieci)               |
|------------|------------------------------------|--------------------------------------|
| `Task`     | zadanie = kanwa 2D (korzeń: tylko pojemnik na oś) | `TaskList`, `Calendar`, `MindMap`, `Note`, `Task`, `Agenda` (korzeń też `Timeline`) |
| `TaskList` | lista kart bez terminu (jak w Trello)   | `Task`                               |
| `Calendar` | kalendarz zadań z datą             | `Task` (zawsze z `schedule`)          |
| `MindMap`  | mapa myśli (środek fraktala)       | `MindNode`, `Note`                   |
| `MindNode` | myśl: węzeł albo liść              | `MindNode`, `Note` (dowolnie wiele)  |
| `Note`     | notatka                            | (liść)                               |
| `Agenda`   | lista terminów (widok sąsiadów)    | (liść)                               |
| `Timeline` | oś czasu, ekran startowy, jedyna, dziecko korzenia | `Task`, `Note`, `TaskList`, `Calendar`, `MindMap`, `Agenda`, `Event`, `Timetable` |
| `Timetable` | rozkład zajęć: cykl dni powtarzany na osi | `Event`, `Task` (czasy względem cyklu) |
| `Day`      | (0.5) dzień tygodnia; przy wczytaniu jego treść trafia na oś | (nic)   |
| `Event`    | wydarzenie na osi (tylko opis i czas) | (liść)                            |

Tabela żyje w jednym miejscu: `core/src/NestingRules.cpp`.

* **Korzeń** ma stałe id `root` i jest technicznie `Task`, ale nie ma już
  jednego zadania ogólnego: korzeń trzyma tylko oś czasu, nigdzie nie jest
  pokazywany, a `App::pullOut` nie wyjmuje do niego. Wszystko, co tworzy
  użytkownik, leży w zadaniach i notatkach na osi (dzieci `Timeline`), na równi.
  Do 0.6 korzeń był zadaniem ogólnym z własną treścią: `Document::retireRootTask`
  (wołane przy starcie aplikacji, raz) przenosi ją do zwykłego zadania bez
  terminu na osi, z kotwicą na chwilę tej aktualizacji; linki do korzenia
  przechodzą na to zadanie.
* **Nadzadanie** (`Document::wrapInTask`): zadanie w liście albo na kanwie dostaje
  zadanie nad sobą, w tym samym miejscu (na osi: z tą samą kotwicą).
* **Mapy jak foldery** (`Document::moveAs`): mapa przeniesiona pod myśl lub inną
  mapę staje się myślą, a myśl odłączona na kanwę zadania staje się mapą
  (`canChangeKind`: tylko `MindMap` ↔ `MindNode`). Cykle są odrzucane.
* **Jednokierunkowa hierarchia**: `MindMap` zawiera tylko myśli i notatki. Myśl jest
  węzłem (ma pod-myśli) albo zakończeniem drzewa, a oprócz tego może mieć dowolnie
  wiele notatek. Nigdy nie zawiera całych map, list, kalendarzy ani zadań. Poddrzewo mapy myśli nie może więc
  na żadnej głębokości zawierać zadań. Myśl wskazuje zadania tylko przez
  **odnośniki** (`Object::refs`) albo linki w treści.
* **Linki w opisie** każdego obiektu: `[[obj:<id>|etykieta]]` (`core/Links.hpp`).
  Opierają się na stałym id, więc przetrwają zmianę nazwy, przeniesienie
  i synchronizację. UI pokazuje aktualny tytuł celu. „Powiązania” na ekranie
  obiektu pokazują linki wychodzące i obiekty, które o nim wspominają (backlinki).
  Każde powiązanie można usunąć przyciskiem ×
  (`Document::removeLink`: kasuje odnośnik i linki w treści; w tekście zostaje
  tytuł obiektu, który link wyświetlał). W edytorze dotknięcie linku i „Usuń link” robi to samo dla jednego linku.
* Widżety na kanwie mają pozycję (`Object::position`), a karta opisu gospodarza
  kanwy `Object::descPosition`; obie są zapisywane i synchronizowane jak każde inne
  pole. Ustawienia widoku: `TaskList::rowLimit` (wiersze na kanwie, domyślnie 7)
  i `Calendar::weeks` (tygodnie, domyślnie 6).
* **Oś czasu** powstaje sama (`Document::ensureTimeline`, przy starcie aplikacji;
  `create` jej nie tworzy, `move` jej nie przenosi). `Timeline::dayStartHour`
  (domyślnie 4) to godzina zmiany dnia, `Timeline::fadeHours` po ilu godzinach
  przeszłość znika (0 = 24 = nigdy). Wydarzenie bez czasu dostaje najbliższą pełną
  godzinę. `Object::anchorMs` (zadanie, notatka) to chwila postawienia na osi,
  a `Object::doneMs` chwila odhaczenia (`setDone`; notatki też się odhacza).
  Pliki 0.5 (`"week"`, dni) są przy wczytaniu przenoszone: wydarzenia, zadania
  i notatki dni trafiają na oś (z kotwicą na swój dzień), reszta do korzenia
  (a stamtąd, z resztą dawnego zadania ogólnego, do zadania na osi).
* **Widoki przekrojowe** (`core/Views.hpp`): kalendarz C jest *nad* D, gdy
  rodzic C jest ścisłym przodkiem rodzica D (kalendarze obok siebie nie są ani
  nad, ani pod). `calendarTasks` zwraca własne zadania, zadania kalendarzy nad
  nim i wybranych pod nim (`Object::selection`). Lista terminów (`agendaItems`)
  zbiera zadania z datą i wydarzenia z poddrzew sąsiadów niewykluczonych w
  `selection`, chronologicznie; nie schodzi do wnętrza wykonanych zadań.
  `timelinePlaces` mówi, gdzie na osi stoi każde zadanie i notatka
  (`timelinePlace`): bez terminu (dzieci osi) od dnia kotwicy idzie
  z teraźniejszością (`Following`), wcześniej czeka (`Waiting`), po odhaczeniu
  stoi w chwili odhaczenia (`Stopped`); z godziną terminu jest na osi (`OnAxis`)
  do terminu, potem idzie z teraźniejszością jako zaległe; z samym dniem czeka
  na początku dnia, potem idzie z teraźniejszością, zaległe po końcu dnia.
  Zadania z terminem są zbierane z całego dokumentu poza wnętrzem wykonanych zadań. `timelineDayStart` / `timelineNextDay`
  liczą dni od `dayStartHour`.
* Kolejność dzieci = kolejność w `children` (zmieniana przez drag-and-drop).
* Przeniesienie zadania do kalendarza nadaje mu datę, a przeniesienie do listy ją
  usuwa. Przeniesienie obiektu do własnego poddrzewa jest odrzucane (cykl).

## Serializacja i przyszła synchronizacja

`core/Serialization.hpp` zapisuje JSON (własny parser, bez zależności):

```json
{ "format": "drugie", "schemaVersion": 1, "deviceId": "…", "savedAtMs": 0,
  "objects": [ { "id": "root", "kind": "task", "parent": "", "children": ["…"],
                 "title": "…", "body": "…", "refs": [], "createdMs": 0,
                 "updatedMs": 0, "rev": 3, "updatedBy": "<deviceId>" } ] }
```

* Obiekty są zapisane **płasko**, a nie jako zagnieżdżone drzewo. Można więc
  wymieniać i scalać pojedyncze obiekty.
* Każdy obiekt ma `rev`, `updatedMs` i `updatedBy`, co wystarcza do scalania
  „last-writer-wins” per obiekt.
* Usunięte obiekty zostają jako **nagrobki** (`deleted: true`), żeby usunięcie
  dotarło na drugie urządzenie.
* Id są losowe (128 bitów), więc oba urządzenia mogą tworzyć obiekty offline.
* Wczytanie naprawia plik łamiący reguły (sieroty, cykle, zakazane zagnieżdżenia)
  zamiast go odrzucać, i raportuje naprawy.
* `Document` emituje zdarzenia `Change`. Przyszła warstwa synchronizacji
  podłączy się do nich tak jak dziś autozapis.

## Widoki

| obiekt | widok główny | plik |
|---|---|---|
| oś czasu (ekran startowy) | ciągła oś godzin: wydarzenia po lewej, elementy po prawej | `app/TimelineScreen` |
| terminy (w lewo od osi) | wszystkie terminy chronologicznie | `app/DeadlinesScreen` |
| zadanie | kanwa 2D z widżetami i kartą opisu | `app/CanvasScreen` + `app/CanvasLayout` |
| mapa myśli / myśl | kanwa: przypięty fraktal, nad nim opis, wokół notatki | `app/CanvasScreen` + `app/FractalLayout` |
| kalendarz | miesiąc z nazwami wydarzeń + plan dnia | `app/CalendarScreen` |
| lista, notatka, „szczegóły” (ⓘ) | karty tekstu i kafelki | `app/ObjectScreen` |

**Rozkłady zajęć.** `Timetable` ma cykl `cycleDays` dni (0 = 7), dzień startu
(`anchorMs`) i odwołanie `[pauseFrom, pauseTo)`. Czasy jego wydarzeń i zadań są
względne (`dzień * kDayMs + pora dnia`, `Document::setSchedule` pilnuje cyklu).
Włączone rozkłady to `Timeline::selection`; `core::timetableOccurrences` rozwija je
w powtórzenia (od dnia startu, z pominięciem odwołania), a odhaczone powtórzenia
zadania to `Task::doneOccurrences` (`setOccurrenceDone`). Agenda, terminy i
`timelinePlaces` pomijają wnętrze rozkładów. `TimetableScreen` pokazuje cykl jako oś
(pas wydarzeń wspólny z osią czasu: `app/EventLane`).

**Jedna kanwa.** `CanvasScreen` jest jedyną kanwą: nieograniczona (zadanie, mapa,
myśl: reguły przylegania z `CanvasLayout`, karta opisu) albo ograniczona
(`setBounded`: rozmiar, członkowie, „+”, `onLeave`, `onLeaveSide`): elementy stoją
dowolnie w jej krawędziach, ale nie nachodzą na siebie (`canvas::nearestFree` /
`separate`), bez karty opisu i paska, z polem odhaczenia w rogu. Oś czasu używa
ograniczonej jako „kanwy teraz” (24 h wysokości, szerokość 16:9): osobnej warstwy
z elementami idącymi z teraźniejszością (`timelinePlaces`, tryb `Following`). Leży na
widoku osi jak kartka (`TimelineScreen::drawSheet`, cienki cień): po prawej od osi, za
kolumną zadań z terminem (`kDatedScale`), z górą na teraz. Przeciągnięta w lewo
(gest zaczęty na kartce, w granicach 45° od lewej; odchylenie blokuje ją do puszczenia
palca, a gest przesuwa wtedy widok) przykrywa widok
(`sheetRect` od spoczynku do pozycji nad widokiem, gdzie `CanvasScreen::placeAt` stawia
prawdziwą kanwę), a oś zwija się w pasek po lewej (`drawFoldedAxis`); przeciągnięcie
w prawo, dotknięcie paska albo Wstecz ją odkłada, a mocne pociągnięcie za górną/dolną
krawędź (`CanvasScreen::kLeavePull`) odkłada ją w przeszłość/przyszłość. Na samej osi zostają tylko zadania z terminem, wydarzenia,
powtórzenia rozkładów i odhaczone elementy.

**Dzisiaj jako kanwa.** Pionowo oś liczy „u” (`TimelineScreen::uOf`): czas w dp,
a od końca dzisiejszego dnia z dodaną przerwą długości dotychczasowej części dnia.
Dzięki temu dzisiejsza kanwa ma zawsze wysokość doby i górę w „teraz”: oś przerywa
się na końcu dnia (różowa kropka), następny dzień zaczyna się na jej dolnej krawędzi,
a widok dzisiaj i dalej przesuwa się razem z „teraz”. Elementy osi bez terminu mają
`position` (x od pierwszej kolumny, y od „teraz”) i nie ustępują miejsca innym.

**Oś czasu.** Na dole historii zawsze jest oś czasu (`App::validateHistory`);
Wstecz na niej zamyka aplikację (a gdy kanwa teraz jest wysunięta, zwija ją:
`Screen::handleBack`). Czas biegnie liniowo (`TimelineScreen::kHourH` dp na
godzinę) przez wszystkie dni i przewija się swobodnie; widok trzyma się tylko
teraźniejszości (`inNow_`: od „teraz” do dolnej krawędzi dzisiejszej kanwy) —
wyjście z niej w obie strony to gumka (widok idzie za palcem w 45%) i puszczenie
dalej niż `kPageDist`; po powrocie na teraźniejszość widok znów się jej trzyma.
Dotknięcie daty u góry otwiera `MonthSheet` (skok do dnia). Kółko myszy
działa tak samo. Poza najbliższymi 24 godzinami pojawia się okrągły przycisk
powrotu (`showNow`). Tło i oś mają trzy strefy: przeszłość, teraźniejszość (od
teraz do końca dnia: różowa, najmocniejsza) i przyszłość; elementy w przeszłości
i przyszłości są rysowane bledziej (`ui::AlphaRenderer`).

Po lewej wydarzenia (własne `Event` i z telefonu, `ui::DeviceCalendarService`)
dzielą się na grupy nakładających się; w grupie każde dostaje kolumnę, licząc od
osi w lewo. Wydarzenie samo w grupie, dość wysokie, z nazwą mieszczącą się w pasie,
jest szeroką kapsułą z napisem w środku; pozostałe są wąskimi kapsułami
z chorągiewką w lewo (kreska na początku, godzina nad nią, nazwa i czas trwania pod
nią, przesunięta niżej, gdy poprzednia jeszcze zajmuje miejsce). Wydarzenia
całodniowe są paskami pod nazwą swojego dnia. Po prawej elementy z `timelinePlaces`,
rysowane przez `CanvasScreen` tak jak na kanwie (`beginEmbedded` / `drawEmbedded`;
`tapEmbedded` obsługuje dotknięcia wierszy, odhaczanie zadań na listach i otwieranie),
a wszystko poza zadaniem ma pole odhaczenia w rogu (`supportsDone`; na osi odhacza
się każdy element poza myślą i wydarzeniem). Zadania z godziną łączą się z osią w swojej
godzinie; reszta wygląda dokładnie jak na kanwie zadania (bez kresek i pasków);
nie zasłaniają się nawzajem (niższy zjeżdża w dół). `Object::position.x` to
przesunięcie w bok. Całość jest rysowana w układzie widoku przez `TransformRenderer`
z zoomem (szczypanie, Ctrl + kółko; na starcie tak, by elementy zmieściły się na
szerokość). Przeniesiony na pasek u góry element trafia do kosza. Widok przesuwa się
swobodnie w obu kierunkach naraz; w lewo za oś działa gumka (jak na krawędzi dnia),
a mocniejsze pociągnięcie otwiera `DeadlinesScreen`, chyba że za krawędzią palec
odbił o ponad 45° od kierunku pociągnięcia (blokada trwa do puszczenia palca) (`App::openDeadlines`, `core::deadlines`:
zadania z datą i wydarzenia z całego dokumentu poza wnętrzem wykonanych elementów).

**Kalendarze telefonu.** `platform/sdl3/SdlCalendar` woła przez JNI
`DrugieActivity.queryCalendar` (CalendarContract.Instances, widoczne kalendarze);
bez uprawnienia prosi raz o `READ_CALENDAR` (`SDL_RequestAndroidPermission`).
`App::deviceEvents` trzyma wyniki w pamięci i odświeża je co 30 s (pusty wynik
co 3 s, bo dostęp mógł właśnie zostać przyznany).

**Kanwa.** Każda kanwa pokazuje kartę opisu swojego gospodarza (tytuł, treść
z linkami, powiązania z ×, a dla zadania termin; „+ Nadzadanie” mają tylko zadania
stojące na osi, w innych miejscach zagnieżdżenie zmienia się przeciąganiem). Na kanwie
zadania karta jest zwykłym widżetem. Na kanwie mapy lub myśli fraktal jest
przypięty pośrodku (element `fixed` w `CanvasLayout`, którego nic nie przesuwa),
opis nad nim, a notatki są układane wokół (`placeNear`).

Widżety (lista jak kolumna Trello, przewijana w środku, gdy ma więcej wierszy niż
limit; kalendarz z siatką tygodni, cieniowanym weekendem i znacznikami wydarzeń;
mapa myśli; notatka; karta podzadania) przesuwa się przytrzymaniem. Elementy nie
mają ikon rodzaju, poznaje się je po wyglądzie. Kalendarz jest o 30% węższy od
pozostałych. Notatka nie zawija tekstu: każdy akapit to linijka, a skala tekstu
jest taka, by najdłuższa wypełniła szerokość, ale tekst jest najwyżej 1,3 raza
mniejszy od nazwy. Róg notatki zmienia
jej rozmiar (`Object::size`, `Document::setSize`), a tekst wyższy od niej
przewija się w środku. Notatka węższa od widżetu ma nazwę (i nagłówek)
pomniejszone w tej samej proporcji (najmniej 0,3). Mapa myśli
nie ma karty: fraktal z podpisem jest rysowany wprost na tle, więc jej kształt
wynika z układu gałęzi; do reguł odstępu i przylegania liczy się prostokąt
opisany na gałęziach i podpisie. Reguły z `CanvasLayout`:

* odstęp między sąsiadami to zawsze dokładnie `kGap` (16 dp),
* każdy widżet przylega do co najmniej jednego innego (wspólna krawędź ≥ 24 dp)
  i jest połączony z kartą opisu łańcuchem przylegających widżetów (karta to
  `root`, elementy `fixed` też się liczą): nie ma wysp,
* upuszczenie między widżetami wciska element, a przeszkadzające są rozpychane
  wzdłuż osi, na której leżą względem miejsca upuszczenia (w kolumnie w dół lub w górę,
  w rzędzie w bok); kolejne widżety przesuwają się w tę samą stronę,
* grupa odcięta od karty opisu (np. gdy zabrano widżet, który ją łączył)
  przesuwa się w całości, z zachowaniem kształtu, najkrótszą drogą tak, by znów
  przylegała do połączonej części; gdy nie ma na to wolnego miejsca, dołącza
  pojedynczo z rozpychaniem.

**Przezroczystość przy przeciąganiu.** Przeciągany element jest rysowany przez
`ui::AlphaRenderer`, który mnoży krycie każdego koloru przez
`widgets::kDraggedOpacity` (0,55), więc cel pod palcem pozostaje widoczny. Cele
upuszczenia, pasek u góry i przewijanie przy krawędzi zależą od palca.

**Zagnieżdżanie przeciąganiem.** Palec nad innym elementem oznacza włożenie do
niego (`CanvasScreen::dropTargetAt`), jeśli rodzaj pasuje (`kindInside`); jeśli
nie, element jest podświetlony na czerwono i upuszczenie niczego nie zmienia.
Dopóki palec jest nad elementem, układ się nie przesuwa (podgląd nie rozpycha
widżetów, bo element uciekałby spod palca), a rozpychanie działa tylko nad wolną
kanwą. Cele: karta zadania i wiersz listy (do tego zadania; zadanie na brzegu
wiersza trafia między wiersze), mapa (w dowolnym miejscu) i myśl na przypiętym
fraktalu (mapa lub myśl staje się tam myślą), lista (zadania) i kalendarz
(zadania: na dzień pod palcem, poza dniami na dziś). Wiersz upuszczony na wolnej kanwie staje się kartą zadania. Na liście
kafelków (`ObjectScreen`) środek innego kafelka zagnieżdża. Podczas przeciągania
pasek u góry (`widgets::dragBar`) ma po lewej kwadrat „wyjmij”, a resztę zajmuje
kosz. `App::pullOut` przenosi element do najbliższego przodka otwartego elementu
(dla myśli: jej rodzica), który może go zawierać, zaraz za elementem, z którego
wyszedł; z zadania na osi zadanie lub notatka trafia na oś, a co innego nie ma
dokąd wyjść (kwadrat jest wyszarzony). Pozycja na kanwie jest przy
przeniesieniu czyszczona (`Document::move`), bo dotyczyła kanwy starego rodzica,
a zadanie wyjęte z kalendarza traci datę.

Nowe widżety układają się w rzędach szerokości ekranu (na telefonie w jednej
kolumnie). Kanwa szersza od ekranu otwiera się oddalona tak, by zmieściła się
szerokość (zoom nie mniejszy niż 0,6).

**Powiększenie i poziom szczegółów.** Szczypanie (albo Ctrl + kółko) zmienia
zoom kanwy od 0,3 do 4 wokół palców. Układ widżetów nie zależy od zoomu: kanwa
rysuje w „współrzędnych widoku” przez `ui::TransformRenderer`, a SDL rasteryzuje
przeskalowany tekst w rozmiarze kwantowanym co 1/8, więc jest ostry. Przy
oddaleniu widać wszystko to, co przy zoomie 1, tylko mniejsze. Przy przybliżeniu
dochodzą szczegóły: nazwy odgałęzień na mapach (gdy dysk gałęzi jest dość duży na
ekranie), głębsze odgałęzienia na mapie myśli i nazwy wydarzeń w dniach kalendarza.

**Fraktal.** Otwarta myśl jest w środku, a jej odgałęzienia rozchodzą się co
360°/k. Każda głębsza myśl traktuje krawędź, z której wyrosła, jako jedno
z miejsc, więc kąt między współodgałęzieniami wynosi 360°/(k+1). Poddrzewo każdej
myśli mieści się w dysku o promieniu R. Dziecko ma dysk R' = r·R, gdzie

    r = sin(α/2) / (1 + sin(α/2)),   α = kąt między odgałęzieniami, r ≤ 0,42.

Przy takim r dyski sąsiednich odgałęzień się stykają, ale nie nachodzą. Każdy
poziom zmniejsza się co najmniej r < 1/2 razy, więc rozmiar całego fraktala jest
sumą szeregu geometrycznego: ograniczony na dowolnej głębokości. Dotknięcie myśli
otwiera jej własną kanwę z nią w środku (bez gałęzi, z której pochodzi).
Przytrzymaną myśl można przeciągnąć na inną myśl, do kwadratu „wyjmij” albo do
kosza. Puszczona w miejscu pokazuje akcje: dodawanie, „Przenieś do nadmyśli”,
„Przenieś do…”, „Odłącz jako osobną mapę”, „Doczep do innej mapy…”.

## Interfejs dotykowy (SDL3)

* `SDL_EVENT_FINGER_*` i mysz są zamieniane na `ui::PointerEvent` we współrzędnych
  dp (`SDL_ConvertEventToRenderCoordinates` + skala ekranu).
* Gesty: **tap** otwiera obiekt, **przeciągnięcie** przewija (z bezwładnością),
  **przytrzymanie i przeciągnięcie** przenosi, a **dwa palce** przybliżają kanwę
  (drugi palec podczas przytrzymania jest ignorowany). Upuszczenie na czerwonej
  części paska u góry usuwa obiekt, a na kwadracie w jego lewym rogu wyjmuje go
  poziom wyżej.
* Edytor tekstu: kursor stawia się dotknięciem, przesuwa przytrzymaniem
  i przeciągnięciem albo strzałkami / Home / End. Linki są niepodzielne
  (Backspace tuż za linkiem usuwa cały link).
* Tworzenie: obiekt powstaje dopiero po zatwierdzeniu nazwy; „Anuluj” nic nie dodaje.
* Klawiatura ekranowa: `SDL_StartTextInput` / `SDL_SetTextInputArea`, a wpisany
  tekst przychodzi jako `SDL_EVENT_TEXT_INPUT`.
* Przycisk i gest „wstecz” w Androidzie działają jak strzałka w lewym górnym
  rogu: zamykają nakładki i cofają w historii, a na ekranie startowym wychodzą
  z aplikacji. Klawisz dociera przez `SDL_HINT_ANDROID_TRAP_BACK_BUTTON`. Przy
  przewidującym cofaniu (Android 16, docelowe SDK 36) systemowy gest nie jest już
  klawiszem, dlatego `DrugieActivity` rejestruje `OnBackInvokedCallback`, który
  przekazuje go jako `KEYCODE_BACK`.
* Bezpieczne marginesy (wcięcie, pasek stanu) pochodzą z `SDL_GetWindowSafeArea`.
  W pionie boczne marginesy są zerowane: SDL wlicza do nich strefy gestu „wstecz”
  (~30 dp z każdej strony), w których i tak nic nie ma, więc tylko zwężały aplikację.
* Kamerka przednia: okno sięga pod wycięcie (`LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES`),
  a `DrugieActivity.displayCutout()` podaje jego prostokąty. Gdy to jedna wyspa na
  środku górnej krawędzi (nie wyżej niż pasek), górny margines jest zerowany, a wyspa
  trafia do `ui::Insets::island`: paski górne, chipy na osi i komunikat kosza omijają
  ją (`clearRight`), a karty okien zaczynają się pod nią (`clearTop`). Inne wycięcie
  u góry (z boku, szerokie) odsuwa wszystko pod siebie.
* Zapis: plik `drugie.json` w `SDL_GetPrefPath`. Zapis jest atomowy (plik
  tymczasowy i zmiana nazwy), po 0,8 s bez zmian oraz przy przejściu w tło.

## Co dalej

1. Przeciąganie wydarzeń po osi czasu (dziś: zmiana czasu na stronie wydarzenia).
2. Przeciąganie myśli palcem między gałęziami fraktala (dziś: akcje po przytrzymaniu).
3. Zaznaczanie fragmentu tekstu i schowek w edytorze.
4. Wersja desktopowa: `apps/desktop` na tych samych warstwach i synchronizacja
   oparta na płaskim formacie obiektów.
