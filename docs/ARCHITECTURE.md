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
  przewijanie z bezwładnością) i układ tekstu z linkami.
* **app** rysuje wyłącznie przez `ui::Renderer` i reaguje na `ui::Gesture`.
  Desktop dostanie tu inny układ (np. dwie kolumny) bez zmian w core.
* **platform/sdl3** jest jedynym miejscem z `#include <SDL3/...>`.

## Model danych

Jeden typ `core::Object` z polem `kind`:

| kind       | co to jest                         | może zawierać (dzieci)               |
|------------|------------------------------------|--------------------------------------|
| `Task`     | zadanie = kanwa 2D (też ekran startowy) | `TaskList`, `Calendar`, `MindMap`, `Note` |
| `TaskList` | lista kart bez terminu (jak w Trello)   | `Task`                               |
| `Calendar` | kalendarz zadań z datą             | `Task` (zawsze z `schedule`)          |
| `MindMap`  | mapa myśli (środek fraktala)       | `MindNode`                           |
| `MindNode` | myśl: węzeł albo liść              | `MindNode`, `Note` (dowolnie wiele)  |
| `Note`     | notatka                            | (liść)                               |

Tabela żyje w jednym miejscu: `core/src/NestingRules.cpp`.

* **Korzeń** ma stałe id `root` i jest zwykłym `Task`. Dlatego ekran startowy
  działa tak samo jak wnętrze każdego zadania i pozwala tworzyć listy,
  kalendarze, mapy myśli i notatki.
* **Jednokierunkowa hierarchia**: `MindMap` zawiera tylko `MindNode`. Myśl jest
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
* Widżety na kanwie zadania mają pozycję (`Object::position`), zapisywaną
  i synchronizowaną jak każde inne pole.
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
| zadanie (i ekran startowy) | kanwa 2D z widżetami | `app/CanvasScreen` + `app/CanvasLayout` |
| kalendarz | miesiąc z nazwami wydarzeń + plan dnia | `app/CalendarScreen` |
| mapa myśli / myśl | fraktal odgałęzień | `app/FractalScreen` + `app/FractalLayout` |
| lista, notatka, „szczegóły” (ⓘ) | karty tekstu i kafelki | `app/ObjectScreen` |

**Kanwa.** Widżety (lista jak kolumna Trello, mini-kalendarz z kropkami w dniach
z wydarzeniami, mapa myśli, notatka) przesuwa się przytrzymaniem. Mapa myśli
nie ma karty: fraktal z podpisem jest rysowany wprost na tle, więc jej kształt
wynika z układu gałęzi; do reguł odstępu i przylegania liczy się prostokąt
opisany na gałęziach i podpisie. Reguły z `CanvasLayout`:

* odstęp między sąsiadami to zawsze dokładnie `kGap` (16 dp),
* każdy widżet przylega do co najmniej jednego innego (wspólna krawędź ≥ 24 dp),
* upuszczenie między widżetami wciska element, a przeszkadzające są rozpychane
  wzdłuż osi, na której leżą względem miejsca upuszczenia (w kolumnie w dół lub w górę,
  w rzędzie w bok); kolejne widżety przesuwają się w tę samą stronę,
* widżet, który został bez sąsiada, przyczepia się do najbliższego.

Zadania przeciąga się między listami albo na dzień mini-kalendarza.

**Fraktal.** Otwarta myśl jest w środku, a jej odgałęzienia rozchodzą się co
360°/k. Każda głębsza myśl traktuje krawędź, z której wyrosła, jako jedno
z miejsc, więc kąt między współodgałęzieniami wynosi 360°/(k+1). Poddrzewo każdej
myśli mieści się w dysku o promieniu R. Dziecko ma dysk R' = r·R, gdzie

    r = sin(α/2) / (1 + sin(α/2)),   α = kąt między odgałęzieniami, r ≤ 0,42.

Przy takim r dyski sąsiednich odgałęzień się stykają, ale nie nachodzą. Każdy
poziom zmniejsza się co najmniej r < 1/2 razy, więc rozmiar całego fraktala jest
sumą szeregu geometrycznego: ograniczony na dowolnej głębokości. Dotknięcie myśli
nie przybliża obrazu, tylko otwiera nowy układ z nią w środku (bez gałęzi, z której
pochodzi).

## Interfejs dotykowy (SDL3)

* `SDL_EVENT_FINGER_*` i mysz są zamieniane na `ui::PointerEvent` we współrzędnych
  dp (`SDL_ConvertEventToRenderCoordinates` + skala ekranu).
* Gesty: **tap** otwiera obiekt, **przeciągnięcie** przewija (z bezwładnością),
  a **przytrzymanie i przeciągnięcie** zmienia kolejność kafelków. Upuszczenie
  na czerwonym pasku u góry usuwa obiekt.
* Klawiatura ekranowa: `SDL_StartTextInput` / `SDL_SetTextInputArea`, a wpisany
  tekst przychodzi jako `SDL_EVENT_TEXT_INPUT`.
* Przycisk „wstecz” w Androidzie (`SDL_HINT_ANDROID_TRAP_BACK_BUTTON`) zamyka
  nakładki i cofa w historii, a na ekranie startowym wychodzi z aplikacji.
* Bezpieczne marginesy (wcięcie, pasek stanu) pochodzą z `SDL_GetWindowSafeArea`.
* Zapis: plik `drugie.json` w `SDL_GetPrefPath`. Zapis jest atomowy (plik
  tymczasowy i zmiana nazwy), po 0,8 s bez zmian oraz przy przejściu w tło.

## Co dalej

1. Przybliżanie kanwy dwoma palcami i widok tygodnia w kalendarzu.
2. Przenoszenie myśli między gałęziami (przeciąganie w fraktalu).
3. Edytor tekstu z kursorem w dowolnym miejscu.
4. Wersja desktopowa: `apps/desktop` na tych samych warstwach i synchronizacja
   oparta na płaskim formacie obiektów.
