// nnue.h
#pragma once
#include "position.h"
#include <string>

// Ocena pozycji siecią NNUE.
//
// Obsługiwana architektura: HalfKAv2_hm(Friend) [22528 -> 1536x2] z warstwami
// 15 -> 32 -> 1 i ośmioma "kubełkami" wyjściowymi wybieranymi po liczbie bierek,
// czyli nowoczesne pliki ".nnue" (format 0x7AF32F20, m.in. sieci Stockfisha 16/17).
namespace NNUE {
    // Wczytuje plik sieci. Zwraca false (i wyłącza NNUE), gdy plik nie istnieje
    // albo nie jest obsługiwaną siecią.
    bool load_network(const std::string& filename);

    bool is_loaded();
    const std::string& loaded_file();

    // Stan evaluatora w jednej linii, np. "eval.nnue loaded (HalfKAv2_hm 1536x2-15-32)".
    std::string status();

    // Ocena w centypionach, z punktu widzenia strony na posunięciu.
    int evaluate(const Position& pos);

    // Uzupełnia akumulator cech dla pozycji, nie licząc warstw wyjściowych.
    // Dzięki temu dzieci pozycji liczą tylko różnicę względem rodzica.
    void ensure(const Position& pos);
}
