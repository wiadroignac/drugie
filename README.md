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

Flagi deweloperskie: `--data <folder>`, `--reset`, `--empty`, `--screenshot plik.png`.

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

* **Dotknij** kafelka, aby otworzyć jego widok wewnętrzny. Przycisk **wstecz** (lub `‹`) wraca.
* **+** dodaje obiekt dozwolony w bieżącym miejscu (na ekranie startowym: lista, kalendarz, mapa myśli, notatka).
* **Przytrzymaj i przeciągnij** kafelek, aby zmienić kolejność. Upuść go na czerwonym pasku u góry, aby usunąć.
* Dotknij tytułu lub opisu, aby edytować. W opisie **+ Link** wstawia link do dowolnego obiektu.
* **Dodaj powiązanie** zapisuje odnośnik (np. myśl → zadanie).
