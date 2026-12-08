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
| `Task`     | zadanie = kanwa 2D (też ekran startowy) | `TaskList`, `Calendar`, `MindMap`, `Note`, `Task`, `Agenda` (korzeń też `Week`) |
| `TaskList` | lista kart bez terminu (jak w Trello)   | `Task`                               |
| `Calendar` | kalendarz zadań z datą             | `Task` (zawsze z `schedule`)          |
| `MindMap`  | mapa myśli (środek fraktala)       | `MindNode`, `Note`                   |
| `MindNode` | myśl: węzeł albo liść              | `MindNode`, `Note` (dowolnie wiele)  |
| `Note`     | notatka                            | (liść)                               |
| `Agenda`   | lista terminów (widok sąsiadów)    | (liść)                               |
| `Week`     | kalendarz tygodniowy, jedyny, dziecko korzenia | `Day`                    |
| `Day`      | dzień: kanwa z osią godzin         | `Event` + to, co `Task`              |
| `Event`    | wydarzenie dnia (tylko opis i czas) | (liść)                              |

Tabela żyje w jednym miejscu: `core/src/NestingRules.cpp`.

* **Korzeń** ma stałe id `root` i jest zwykłym `Task`. Dlatego ekran startowy
  działa tak samo jak wnętrze każdego zadania i pozwala tworzyć listy,
  kalendarze, mapy myśli i notatki.
* **Nadzadanie** (`Document::wrapInTask`): zadanie w liście albo na kanwie dostaje
  zadanie nad sobą, w tym samym miejscu. Dla korzenia (id `root` jest stałe)
  cała dotychczasowa zawartość, opis i powiązania przechodzą do nowego zadania
  wewnątrz, linki do korzenia są przepinane na nie, a korzeń dostaje nową nazwę.
  Obok dawnego głównego zadania można więc tworzyć zadania równorzędne.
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
* **Tydzień i dni** powstają same (`Document::ensureWeek`, `ensureDay`; `create`
  ich nie tworzy, `move` ich nie przenosi). Dzień ma `schedule` obejmujący dobę
  (`allDay`), wydarzenie w dniu dostaje domyślnie 9:00–10:00 tego dnia.
  `Week::startHere` pamięta tryb startowy, `Week::fadeHours` po ilu godzinach
  przeszłość znika z osi (0 = 24 = nigdy).
* **Widoki przekrojowe** (`core/Views.hpp`): kalendarz C jest *nad* D, gdy
  rodzic C jest ścisłym przodkiem rodzica D (kalendarze obok siebie nie są ani
  nad, ani pod). `calendarTasks` zwraca własne zadania, zadania kalendarzy nad
  nim i wybranych pod nim (`Object::selection`). Lista terminów (`agendaItems`)
  zbiera zadania z datą i wydarzenia z poddrzew sąsiadów niewykluczonych w
  `selection`, chronologicznie; nie schodzi do wnętrza wykonanych zadań.
  `tasksOnDay` daje zadania z datą danego dnia z całego dokumentu.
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
| zadanie (i ekran startowy) | kanwa 2D z widżetami i kartą opisu | `app/CanvasScreen` + `app/CanvasLayout` |
| mapa myśli / myśl | kanwa: przypięty fraktal, nad nim opis, wokół notatki | `app/CanvasScreen` + `app/FractalLayout` |
| kalendarz | miesiąc z nazwami wydarzeń + plan dnia | `app/CalendarScreen` |
| lista, notatka, „szczegóły” (ⓘ) | karty tekstu i kafelki | `app/ObjectScreen` |
| tydzień | siedem kart dni | `app/WeekScreen` |
| dzień | kanwa z osią godzin zamiast karty opisu | `app/CanvasScreen` |

**Tryby.** Na dole historii jest ekran startowy (korzeń) albo tydzień
(`App::showWeek`, przycisk na pasku). Wybór jest zapisywany w `Week::startHere`.

**Oś dnia.** Rysowana wprost na kanwie: linia z kropkami na końcach, kreska co
godzinę, czerwona linia „teraz”. Wydarzenia (własne `Event` i z telefonu,
`ui::DeviceCalendarService`) dzielą się na grupy nakładających się; w grupie
każde dostaje kolumnę, licząc od osi w lewo. Wydarzenie samo w grupie, dość
wysokie, z nazwą mieszczącą się w pasie, jest szeroką kapsułą z napisem w środku;
pozostałe są wąskimi kapsułami z chorągiewką w lewo (kreska na początku, godzina
nad nią, nazwa i czas trwania pod nią, przesunięta niżej, gdy poprzednia jeszcze
zajmuje miejsce). Zadania z godziną wiszą po prawej, a zadania bez godziny są
kartami nad osią (nie są zapisywane na tej kanwie ani z niej przenoszone).

**Kalendarze telefonu.** `platform/sdl3/SdlCalendar` woła przez JNI
`DrugieActivity.queryCalendar` (CalendarContract.Instances, widoczne kalendarze);
bez uprawnienia prosi raz o `READ_CALENDAR` (`SDL_RequestAndroidPermission`).
`App::deviceEvents` trzyma wyniki w pamięci i odświeża je co 30 s (pusty wynik
co 3 s, bo dostęp mógł właśnie zostać przyznany).

**Kanwa.** Każda kanwa pokazuje kartę opisu swojego gospodarza (tytuł, treść
z linkami, powiązania z ×, a dla zadania termin; „+ Nadzadanie” ma tylko zadanie
ogólne, w innych miejscach zagnieżdżenie zmienia się przeciąganiem). Na kanwie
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
wyszedł. Na zadaniu ogólnym kwadrat jest wyszarzony. Pozycja na kanwie jest przy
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
* Zapis: plik `drugie.json` w `SDL_GetPrefPath`. Zapis jest atomowy (plik
  tymczasowy i zmiana nazwy), po 0,8 s bez zmian oraz przy przejściu w tło.

## Co dalej

1. Przeciąganie wydarzeń po osi dnia (dziś: zmiana czasu na stronie wydarzenia).
2. Przeciąganie myśli palcem między gałęziami fraktala (dziś: akcje po przytrzymaniu).
3. Zaznaczanie fragmentu tekstu i schowek w edytorze.
4. Wersja desktopowa: `apps/desktop` na tych samych warstwach i synchronizacja
   oparta na płaskim formacie obiektów.
