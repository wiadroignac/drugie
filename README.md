# drugie

Mobilna aplikacja do zadań, kalendarzy, map myśli i notatek. Napisana w C++20
z SDL3. Wszystko jest jednym, rekurencyjnie zagnieżdżanym typem obiektu, a ekran
startowy to zwykłe zadanie („zadanie ogólne”), w którym można tworzyć każdy typ
obiektu.

Opis architektury, modelu danych i formatu pliku: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Struktura

```
core/           model danych, reguły zagnieżdżania, linki, JSON   (czyste C++)
ui/             geometria, gesty dotykowe, abstrakcyjny renderer  (czyste C++)
app/            ekrany i nakładki aplikacji                       (czyste C++)
platform/sdl3/  implementacja na SDL3 + SDL3_ttf
apps/mobile/    punkt wejścia aplikacji mobilnej
android/        skrypty budujące APK (+ projekt Gradle)
tests/          testy rdzenia (bez SDL)
```

## Budowanie

### Windows / Linux (podgląd na komputerze)

Wymaga SDL3 i SDL3_ttf (np. MSYS2: `pacman -S mingw-w64-ucrt-x86_64-sdl3 mingw-w64-ucrt-x86_64-sdl3-ttf`).

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
```

```powershell
cmake --build build
```

```powershell
build/tests/drugie_core_tests
```

```powershell
build/apps/mobile/drugie_mobile
```

Flagi deweloperskie: `--data <folder>`, `--reset`, `--empty`, `--screenshot plik.png`,
`--open calendar|mindmap|mindnode|list|note` (otwiera pierwszy obiekt danego rodzaju).

### Android (APK)

Wymaga Android SDK (platforma 36), NDK 27.0.12077973, CMake 3.22.1 z SDK i JDK 17+.

```powershell
python android/setup_sdl.py
```

Skrypt pobiera oficjalne paczki SDL3 / SDL3_ttf dla Androida i rozpakowuje je do
`android/third_party/`. Potem zbuduj APK samymi narzędziami SDK (bez Gradle):

```powershell
python android/build_apk.py --build-dir C:/tmp/drugie-apk
```

APK: `C:/tmp/drugie-apk/drugie.apk` (opcje: `--abi`, `--out`, `--debug`). Jest
podpisany lokalnym kluczem debug (`~/.android/debug.keystore`), więc można go od
razu zainstalować na telefonie. Na Windows użyj krótkiej ścieżki `--build-dir`
(CMake ma limit długości ścieżek).

Alternatywnie projekt Gradle w `android/` otwiera się w Android Studio
(`gradle assembleRelease`, wymaga dostępu do sieci przy pierwszym buildzie).

## Obsługa

* **Ekran startowy i każde zadanie** to kanwa 2D. Przeciągnij palcem, aby ją przesunąć,
  rozsuń dwa palce (na komputerze Ctrl + kółko), aby przybliżyć: z bliska widać więcej,
  np. nazwy gałęzi map i wydarzeń w kalendarzu.
  **+** dodaje listę, kalendarz, mapę myśli, notatkę albo zadanie. **Anuluj** przy nazwie nic nie tworzy.
* **Karta opisu** na każdej kanwie: tytuł, opis z linkami, powiązania, a dla zadania
  **Ustaw termin** (zadanie bez terminu trafia wtedy do kalendarza). Zadanie ogólne
  (ekran startowy) ma też **+ Nadzadanie**: obecna zawartość przechodzi poziom niżej.
* **Przytrzymaj widżet** i przeciągnij go. Widżety trzymają stały odstęp, a każdy
  jest połączony (choćby przez inne) z kartą opisu. Upuszczony między innymi
  rozpycha je, a grupa odcięta od reszty dosuwa się do niej w całości.
* **Przezroczystość przy przeciąganiu**: przeciągany element (widżet, wiersz,
  myśl, wydarzenie, kafelek) jest półprzezroczysty, więc widać, co jest pod nim.
* **Zagnieżdżanie przeciąganiem**: gdy palec jest nad innym elementem, upuszczenie
  wkłada przeciągany element do środka (o ile jego rodzaj tam pasuje; jeśli nie,
  element podświetla się na czerwono i nic się nie dzieje). Działa na kartę
  zadania, wiersz listy (także dla rzeczy spoza listy), mapę lub myśl (staje się
  myślą), listę i kalendarz (zadania: na wskazany dzień albo na dziś), a na liście
  kafelków na środek innego kafelka. Zadanie upuszczone na brzegu wiersza trafia
  między wiersze.
* **Pasek u góry podczas przeciągania**: kwadrat w lewym rogu wyjmuje element
  poziom wyżej (z otwartego zadania, a myśl z jej nadmyśli), reszta paska to kosz.
* **Notatka** na kanwie: jedna linijka na akapit, a najdłuższa wypełnia całą
  szerokość, ale tekst jest najwyżej o ok. 30% mniejszy od nazwy. Róg notatki zmienia jej rozmiar: szerokość ustala wielkość tekstu,
  a tekst wyższy od notatki przewija się w środku. Węższa od widżetu notatka ma
  też mniejszą nazwę.
* Elementy nie mają ikon rodzaju: rozpoznaje się je po wyglądzie.
* **Lista** działa jak kolumna w Trello: dotknij karty, aby ją otworzyć, albo kółka,
  aby ją odhaczyć. Przytrzymaną kartę przeniesiesz na inną listę, na dzień
  w kalendarzu albo na wolną kanwę. Dłuższa niż limit wierszy przewija się w środku
  (limit ustawisz w ⓘ → Ustawienia).
* Zadanie wyjęte z kalendarza traci datę.
* **Kalendarz na kanwie** pokazuje 6 tygodni (liczba w ⓘ → Ustawienia), z siatką
  i cieniowanym weekendem.
* **Kalendarz**: dotknięcie otwiera pełny miesiąc z nazwami wydarzeń. Przytrzymaj
  wydarzenie, aby przenieść je na inny dzień. Przesuń palcem w bok, aby zmienić miesiąc.
* **Kalendarze nad i pod sobą**: kalendarz pokazuje też zadania wszystkich kalendarzy
  położonych wyżej w drzewie (na kanwach zadań, w których leży), a z kalendarzy niżej
  tylko te zaznaczone w ⓘ. Zadania z innych kalendarzy są bledsze.
* **Lista terminów** (widżet „Terminy”): nadchodzące zadania z datą i wydarzenia
  z elementów obok niej, chronologicznie; zaległe na czerwono. Domyślnie czerpie ze
  wszystkiego obok (także dodanego później); odznaczysz źródła w ⓘ. Wykonane zadanie
  znika z listy, gdy minie jego termin, a zawartość wykonanego zadania nie jest na
  niej pokazywana (poza listą postawioną wewnątrz tego zadania).
* **Kanwa / Tydzień**: przycisk na pasku ekranu startowego przełącza na kalendarz
  tygodniowy (jedyny), a w nim przycisk „Kanwa” wraca. Aplikacja otwiera się w ostatnio
  wybranym trybie. Tydzień to siedem kart dni z wydarzeniami i zadaniami na ten dzień
  (z całej aplikacji); strzałki zmieniają tydzień.
* **Dzień** działa jak zadanie: kanwa, na której układasz cokolwiek, ale zamiast karty
  opisu ma **oś godzin** (kropki na 0:00 i 24:00, kreska co godzinę, czerwona linia
  „teraz”). Wydarzenia są kapsułami po lewej, a nakładające się stają w kolejnych
  kolumnach. Gdy napisy nie mieszczą się w kapsule, wydarzenie ma „chorągiewkę”:
  kreskę z godziną początku nad nią, a pod nią nazwę i czas trwania. Zadania
  z godziną wiszą po prawej, połączone z osią, a te bez godziny są kartami nad osią.
  Dotknięcie wolnej części osi dodaje wydarzenie na tę godzinę. Wydarzenia mają tylko
  stronę opisu (tam też „Zmień czas”).
* **Kalendarze telefonu** (Google i inne, tylko Android, tylko do odczytu) pojawiają
  się na osi obok wydarzeń dodanych w aplikacji. Pierwsze wejście do dnia lub tygodnia
  prosi o dostęp do kalendarza.
* **Przeszłość na osi** znika po czasie ustawionym w ⓘ tygodnia (domyślnie 24 h, czyli
  nigdy).
* **Mapa myśli** to fraktal, na kanwie rysowany bez ramki, wprost na tle. Dotknięcie myśli
  otwiera jej kanwę: nad mapą treść myśli i linki do niej, wokół notatki. Przytrzymaną myśl
  przeciągniesz na inną myśl albo do kwadratu „wyjmij”. Puszczona w miejscu pokazuje akcje
  (przeniesienie do nadmyśli lub innej myśli, odłączenie jako mapa). Mapę upuszczoną na
  środek innej mapy doczepiasz do niej.
* **Edytor**: dotknij tekstu, aby postawić kursor, przytrzymaj i przeciągnij, aby go przesunąć.
* Upuszczenie czegokolwiek na czerwonej części paska u góry usuwa to.
* Systemowy gest / przycisk **wstecz** działa jak strzałka w lewym górnym rogu.
* **ⓘ** otwiera szczegóły: tytuł, opis z linkami (**+ Link**) i powiązania.
  **×** przy powiązaniu je usuwa. W edytorze dotknij linku i wybierz **Usuń link**.
