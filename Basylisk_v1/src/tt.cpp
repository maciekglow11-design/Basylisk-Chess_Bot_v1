#include "tt.h"
#include <algorithm>

TranspositionTable TT;

void TranspositionTable::resize(size_t mb) {
    mb = std::max<size_t>(mb, 1);
    const size_t entries = (mb * 1024 * 1024) / sizeof(TTEntry);
    size_t size = 1;
    while (size <= entries / 2) size <<= 1;
    table.assign(size, TTEntry{});
    mask = size - 1;
}

void TranspositionTable::clear() {
    std::fill(table.begin(), table.end(), TTEntry{});
}

TTEntry* TranspositionTable::probe(uint64_t key, bool& found) {
    if (table.empty())
        resize(1);
    TTEntry* e = &table[key & mask];
    found = (e->bound != 0 && e->key == key);
    return e;
}

void TranspositionTable::store(uint64_t key, int depth, int value, int bound, Move move) {
    if (table.empty())
        resize(1);
    TTEntry* e = &table[key & mask];
    if (e->key != key || depth >= e->depth) {
        e->key = key;
        e->depth = uint8_t(depth);
        e->value = int16_t(value);
        e->bound = uint8_t(bound);
        e->move = move.data;
    }
}