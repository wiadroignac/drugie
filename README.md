# drugie

Mobilna aplikacja do zadań, kalendarzy, map myśli i notatek. Napisana w C++20
z SDL3. Wszystko jest jednym, rekurencyjnie zagnieżdżanym typem obiektu. Ekran
startowy to oś czasu, a stojące na niej zadania są kanwami, na których można tworzyć
każdy typ obiektu.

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

* **Oś czasu** to ekran startowy: jedna ciągła oś godzin przez wszystkie dni, z dzisiejszym
  dniem na wejściu. Dzień zmienia się o 4:00 (do zmiany w ⓘ → „Nowy dzień od godziny”).
  Między dniami przewija się swobodnie; tylko wyjście z różowego „teraz” (w przeszłość
  albo przyszłość) wymaga mocniejszego pociągnięcia. Gdy oglądasz czas poza najbliższymi
  24 godzinami, okrągły przycisk ze strzałką (na środku, u góry albo na dole) wraca do
  teraźniejszości. Nie ma górnego paska: u góry jest tylko krótka data dnia („Pt 11.12”:
  różowa dziś, szara w przeszłości, niebieska w przyszłości) w lewym górnym rogu,
  a pod nią wydarzenia całodzienne jedno pod drugim (trzy, potem „+N”); przy kanwie teraz
  na całym ekranie dzisiejsza data i wydarzenia całodzienne są mniejsze, w rogu nad
  zwiniętą osią i nie szersze od niej; dotknięcie daty otwiera miesiąc, z którego przejdziesz do dowolnego dnia. ⓘ to
  pływający okrągły przycisk.
  * Teraźniejszość (od teraz do końca dnia) ma najmocniejsze kolory i różową oś,
    przeszłość jest bardziej szara, a przyszłość chłodniejsza.
  * **Kanwa teraz** to osobna warstwa (ograniczona: wysoka na dobę, szeroka 16:9). Leżą
    na niej elementy bez terminu (od dnia początku) i zadania po terminie; na osi zostają
    tylko zadania z terminem przed jego upływem (z samym dniem: na końcu swojego dnia).
    Leży na widoku osi jak kartka na stole (z cienkim cieniem), po prawej stronie osi, za
    kolumną zadań z terminem (wiszących na osi o 30% mniejszych niż wcześniej). Przeciągnięta
    palcem w lewo (w stronę osi) przykrywa widok, a oś zwija się w pasek po lewej; gest musi
    zacząć się na kartce i iść w lewo (odchylenie o ponad 45° blokuje ją do puszczenia palca); przeciągnięcie w prawo, dotknięcie paska albo Wstecz odkłada
    ją na miejsce, a mocne pociągnięcie za jej górną lub dolną krawędź odkłada ją i przechodzi
    do przeszłości albo przyszłości.
    To ta sama kanwa co w zadaniach, tylko bez reguły przylegania i bez wychodzenia poza
    krawędzie; elementy na niej nie nachodzą na siebie.
  * **Dzisiaj to kanwa** wysoka na całą dobę, której górna krawędź to „teraz”. Oś
    biegnie po niej od teraz do końca dnia (zakończona pełną różową kropką) i tam się
    przerywa; następny dzień zaczyna się na dolnej krawędzi kanwy. Miniona część dnia
    wyjeżdża w górę, w przeszłość, więc przerwa rośnie z upływem dnia. Elementy bez
    terminu stoją w dowolnym miejscu tej kanwy i jadą razem z teraźniejszością. Odhaczone
    nie zostają na kanwie: zostają na osi w chwili odhaczenia. Karty zadań z terminem
    wiszą przy osi o 25% mniejsze.
  * Po lewej stronie osi są wydarzenia: z kalendarzy telefonu (Google i inne, tylko
    Android, tylko do odczytu; za pierwszym razem aplikacja prosi o dostęp) i dodane
    w aplikacji. Nakładające się wydarzenia stają w kolejnych kolumnach. Gdy napisy nie
    mieszczą się w kapsule, wydarzenie ma „chorągiewkę”: kreskę z godziną początku nad
    nią, a pod nią nazwę i czas trwania. Dotknięcie lewej strony dodaje wydarzenie na tę
    godzinę; wydarzenia mają tylko stronę opisu (tam też „Zmień czas”).
  * Po prawej są elementy: zadania, notatki, listy, kalendarze, mapy myśli i „Terminy”.
    Wyglądają tak jak na kanwie (lista z wierszami, kalendarz z siatką, fraktal mapy…),
    a wszystko poza zadaniem ma dodatkowo pole odhaczenia w lewym górnym rogu. Elementy
    dodane na osi (dotknięcie prawej strony albo „+”) nie mają terminu, tylko początek,
    którego nie pokazują: przesuwają się razem z teraźniejszością, aż je odhaczysz,
    i wtedy zostają w miejscu odhaczenia. Nie da się ich dodać w przeszłości. Dodane na
    późniejszy dzień czekają tam, a od tego dnia przesuwają się z teraźniejszością.
  * Zadania z terminem (z całej aplikacji) mają na osi zaznaczony koniec: z godziną
    wiszą przy osi na tę godzinę, a bez godziny czekają na początku swojego dnia
    i w nim idą z teraźniejszością. Po terminie odczepiają się od osi, idą
    z teraźniejszością na czerwono jako zaległe i zatrzymują się w chwili odhaczenia.
  * Przytrzymany element przesuniesz w bok, a element bez terminu także na późniejszy
    dzień (albo z powrotem do teraźniejszości). Upuszczony na pasku u góry (kosz) jest
    usuwany.
  * Rozsuń dwa palce (na komputerze Ctrl + kółko), aby przybliżyć lub oddalić całą oś.
  * **Rozkłady zajęć**: powtarzalne wydarzenia i zadania. Tworzy się je w ⓘ osi czasu
    („+ Nowy rozkład”), na ich własnej osi: dzień 1 do ostatniego (domyślnie tydzień,
    długość w ⓘ rozkładu). Dotknięcie po lewej dodaje wydarzenie, po prawej zadanie.
    W ⓘ osi czasu zaznaczony rozkład powtarza się na osi od wybranego dnia; każde
    powtórzenie zadania odhacza się osobno. „Odwołaj na czas…” pokazuje miesiąc: dni,
    w które rozkład obowiązuje, i dni odwołane (przekreślone); dotknięcie pierwszego
    i ostatniego dnia odwołuje okres (ten sam okres jeszcze raz go przywraca), „×”
    przywraca wszystko.
  * Elementy stoją tylko po prawej stronie osi; lewa jest dla wydarzeń. Przesunięcie
    widoku w lewo dalej niż oś i jej wydarzenia (z oporem, jak przy zmianie dnia)
    otwiera osobny ekran **Terminy**: wszystkie terminy chronologicznie (najpierw
    zaległe, potem dzień po dniu). Jeśli za krawędzią palec skręci o ponad 45° od
    tego kierunku, ekran się nie otworzy, dopóki nie puścisz palca. Poza tym widok
    przesuwa się swobodnie w każdą stronę.
  * Przeszłość znika z osi po czasie ustawionym w ⓘ (domyślnie 24 h, czyli nigdy).
  Nie ma już jednego zadania ogólnego: dawne zadanie ogólne (z całą zawartością) jest
  zwykłym zadaniem bez terminu na osi, z początkiem w dniu aktualizacji do 0.7.
  Karta zadania otwiera jego rekurencyjne elementy.
* **Każde zadanie** to kanwa 2D. Przeciągnij palcem, aby ją przesunąć,
  rozsuń dwa palce (na komputerze Ctrl + kółko), aby przybliżyć: z bliska widać więcej,
  np. nazwy gałęzi map i wydarzeń w kalendarzu.
  **+** dodaje listę, kalendarz, mapę myśli, notatkę albo zadanie. **Anuluj** przy nazwie nic nie tworzy.
* **Usuwanie**: każdy element i wydarzenie ma w ⓘ czerwony przycisk „Usuń”, który
  najpierw pyta, czy na pewno.
* **Lista zadań** nie ma własnego odhaczenia: jest zrobiona, gdy wszystkie jej zadania
  są zrobione. Nowe zadanie pojawia się na górze, a odhaczone od razu zjeżdża pod
  niezrobione.
* **Odhaczanie z niezrobionymi zadaniami w środku** pyta najpierw: pokazuje je jak
  listę (można je odhaczyć od razu) i daje „Zignoruj zadania” albo „Anuluj”.
* **Pokazuj od**: zadanie z terminem może mieć w ⓘ dzień, od którego widać je
  w „Terminach” i listach terminów (oś czasu pokazuje je zawsze).
* **Karta opisu** na każdej kanwie (tytuł i opis edytuje się w miejscu tekstu): tytuł, opis z linkami, powiązania, a dla zadania
  **Ustaw termin** (zadanie bez terminu trafia wtedy do kalendarza; zadanie na osi
  zostaje na niej). Zadanie stojące na osi ma też **+ Nadzadanie**: nowe zadanie zajmuje
  jego miejsce na osi i zawiera je.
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
