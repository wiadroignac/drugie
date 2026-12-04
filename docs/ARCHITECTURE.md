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
| `Task`     | zadanie / kafelek / ekran startowy | `TaskList`, `Calendar`, `MindMap`, `Note` |
| `TaskList` | lista kafelków bez terminu         | `Task`                               |
| `Calendar` | kalendarz zadań z datą             | `Task` (zawsze z `schedule`)          |
| `MindMap`  | mapa myśli                         | `MindNode`                           |
| `MindNode` | pojedyncza myśl                    | `MindMap`, `Note`                    |
| `Note`     | notatka                            | (liść)                               |

Tabela żyje w jednym miejscu: `core/src/NestingRules.cpp`.

* **Korzeń** ma stałe id `root` i jest zwykłym `Task`. Dlatego ekran startowy
  działa tak samo jak wnętrze każdego zadania i pozwala tworzyć listy,
  kalendarze, mapy myśli i notatki.
* **Jednokierunkowa hierarchia**: `MindMap` zawiera tylko `MindNode`, a `MindNode`
  nigdy nie zawiera list, kalendarzy ani zadań. Poddrzewo mapy myśli nie może więc
  na żadnej głębokości zawierać zadań. Myśl wskazuje zadania tylko przez
  **odnośniki** (`Object::refs`) albo linki w treści.
* **Linki w opisie** każdego obiektu: `[[obj:<id>|etykieta]]` (`core/Links.hpp`).
  Opierają się na stałym id, więc przetrwają zmianę nazwy, przeniesienie
  i synchronizację. UI pokazuje aktualny tytuł celu. „Powiązania” na ekranie
  obiektu pokazują linki wychodzące i obiekty, które o nim wspominają (backlinki).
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

1. Widok kalendarza (siatka tygodnia/miesiąca, przeciąganie zadań między dniami).
2. Widok mapy myśli (płótno, przesuwanie węzłów, rysowanie połączeń).
3. Przenoszenie obiektów między kontenerami (przeciąganie na kafelek / „przenieś do…”).
4. Edytor tekstu z kursorem w dowolnym miejscu.
5. Wersja desktopowa: `apps/desktop` na tych samych warstwach i synchronizacja
   oparta na płaskim formacie obiektów.
