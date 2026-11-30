# Basylisk

Silnik szachowy UCI napisany w C++20. Projekt buduje się w Visual Studio oraz
przez CMake na Windowsie, Linuxie i macOS.

## Budowanie

Wymagane: kompilator C++20 i CMake 3.20 lub nowszy.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release --output-on-failure
```

W Visual Studio otwórz folder projektu z plikiem `CMakeLists.txt` albo użyj
tych samych poleceń w Developer PowerShell. Opcja `-DBASYLISK_NATIVE=ON`
włącza `-march=native` (najszybsza kompilacja na maszynie, na której budujesz).

Uruchomienie testów generatora ruchów bez CTest:

```sh
./build/Basylisk --perft
```

## Obsługiwane funkcje

- protokół UCI: `uci`, `isready`, `position`, `go`, `stop`, `quit`, `eval`;
- ocena NNUE z plików `.nnue` w formacie Stockfisha (architektura
  HalfKP 256x2 -> 32 -> 32 -> 1, czyli sieci Stockfisha 12-15); wyniki są
  zgodne co do jednostki z referencyjnym Stockfishem 12 na tym samym pliku;
- książka otwarć w formacie Polyglot (`book.bin`) z losowaniem ważonym wagą
  pozycji; ruchy poniżej 5% wagi najczęstszego ruchu są odrzucane;
- wyszukiwanie: PVS/alpha-beta z iteracyjnym pogłębianiem, oknami aspiracji,
  tabelą transpozycji, null-move, LMR, redukcją futility/razoring, późnym
  odcinaniem cichych ruchów, heurystyką killer/history i kolejnością ruchów
  opartą o SEE (statyczna wymiana materialu) oraz ciche wyszukiwanie
  z delta-pruningiem i pomijaniem nieopłacalnych bić;
- opcja rozmiaru `Hash`; ta kompilacja używa jednego wątku;
- testy perft dla sześciu standardowych pozycji.

## Pliki danych

Silnik szuka `eval.nnue` i `book.bin` w katalogu roboczym, w podkatalogu
`data/` oraz obok pliku wykonywalnego. Inne ścieżki ustawiają opcje UCI
`EvalFile` i `BookFile`, a książkę wyłącza `OwnBook` ustawione na `false`.

`data/eval.nnue` to sieć HalfKP 256x2 z ery Stockfisha 12, a `data/book.bin`
to książka Polyglot `Performance.bin` (92 954 pozycji, kolekcja CodeKiddy,
plik z repozytorium `ChrisWhittington/polyglot-books`). Obie można podmienić
na własne — dowolna sieć HalfKP 256x2-32-32 i dowolna książka Polyglot.

## Siła

Pomiar na 120 partyjkach po 100 ms na ruch (jedno wątko, Hash 16 MB,
bez książki): nowe wyszukiwanie wygrało 108:11:1 z poprzednią wersją, czyli
około +500 Elo. W meczach ze Stockfishem 12 na tym samym sprzęcie silnik
wygrywa ze Stockfishem ograniczonym do 2000 Elo, remisuje z 2400 Elo
i przegrywa z pełną siłą Stockfisha. Osiągnięcie poziomu najlepszego
Stockfisha wymagałoby jego własnego wyszukiwania (MCTS + głębokie sieci),
a nie strojenia tego silnika.

## Ograniczenia

- jedna nitka wyszukiwania (opcja `Threads` przyjmuje tylko 1);
- tablice Syzygy (`tbprobe.cpp`) pozostają nieaktywną atrapą;
- akumulator NNUE jest liczony od zera przy każdej ocenie (bez przyrostowej
  aktualizacji), więc NPS jest kilkukrotnie niższy niż w Stockfishu.
