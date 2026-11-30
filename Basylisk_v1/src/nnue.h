// nnue.h
#pragma once
#include "position.h"
#include <string>

// Ocena pozycji siecią NNUE w formacie Stockfisha.
// Obsługiwana architektura: HalfKP(Friend)[41024->256x2] -> 32 -> 32 -> 1,
// czyli pliki ".nnue" używane przez Stockfisha 12-15 (np. "eval.nnue").
namespace NNUE {
    // Wczytuje plik sieci. Zwraca false (i wyłącza NNUE), gdy plik nie istnieje
    // albo nie jest obsługiwaną siecią.
    bool load_network(const std::string& filename);

    bool is_loaded();
    const std::string& loaded_file();

    // Stan evaluatora w jednej linii, np. "eval.nnue loaded (HalfKP 256x2-32-32)".
    std::string status();

    // Ocena w jednostkach wewnętrznych sieci (ok. 208 na pionka),
    // z punktu widzenia strony na posunięciu.
    int evaluate_internal(const Position& pos);

    // Ocena w centypionach, z punktu widzenia strony na posunięciu.
    int evaluate(const Position& pos);
}
