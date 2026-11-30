# Basylisk

Silnik szachowy UCI napisany w C++20. Projekt buduje się w Visual Studio oraz
przez CMake na Windowsie, Linuxie i macOS.

## Budowanie

Wymagane: kompilator C++20 i CMake 3.20 lub nowszy.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

W Visual Studio otwórz folder projektu z plikiem `CMakeLists.txt` albo użyj
tych samych poleceń w Developer PowerShell.

Uruchomienie testów generatora ruchów bez CTest:

```sh
./build/Basylisk --perft
```

## Obsługiwane funkcje

- protokół UCI: `uci`, `isready`, `position`, `go`, `stop`, `quit`, `eval`;
- przeszukiwanie iteracyjne z alpha-beta, tabelą transpozycji i oceną pozycji;
- ocena NNUE z plików `.nnue` w formacie Stockfisha (architektura
  HalfKP 256x2 -> 32 -> 32 -> 1, czyli sieci Stockfisha 12-15);
- książka otwarć w formacie Polyglot (`book.bin`);
- opcja rozmiaru `Hash`; ta kompilacja używa jednego wątku;
- testy perft dla sześciu standardowych pozycji.

## Pliki danych

Silnik szuka `eval.nnue` i `book.bin` w katalogu roboczym, w podkatalogu
`data/` oraz obok pliku wykonywalnego. Inne ścieżki ustawiają opcje UCI
`EvalFile` i `BookFile`, a książkę wyłącza `OwnBook` ustawione na `false`.

Plik `data/book.bin` w repozytorium to wskaźnik Git LFS, a nie książka
Polyglot — silnik to wykrywa i wypisuje `info string`. Aby korzystać z
książki, podmień go na właściwy plik `book.bin`.

## Ograniczenia

Tablice Syzygy (`tbprobe.cpp`) pozostają nieaktywną atrapą.
