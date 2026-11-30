#pragma once
#include "types.h"
#include <vector>

struct TTEntry {
    uint64_t key = 0;
    uint32_t move = 0;
    int16_t value = 0;
    uint8_t depth = 0;
    uint8_t bound = 0; // 0: none, 1: exact, 2: lower, 3: upper
};

class TranspositionTable {
public:
    void resize(size_t mb);
    void clear();
    bool empty() const { return table.empty(); }
    TTEntry* probe(uint64_t key, bool& found);
    void store(uint64_t key, int depth, int value, int bound, Move move);
private:
    std::vector<TTEntry> table;
    size_t mask = 0;
};

extern TranspositionTable TT;