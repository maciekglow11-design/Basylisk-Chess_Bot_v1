// tbprobe.cpp – stub; podłącz Fathom (https://github.com/jdart1/Fathom)
#include "tbprobe.h"
#include <algorithm>
#include <climits>

namespace Tablebases {
    static bool g_available = false;

    void init(const std::string& path) {
        (void)path;
        // Aby aktywować: dodaj Fathom do CMake i odkomentuj:
        // g_available = tb_init(path.c_str()) != 0;
        g_available = false;
    }

    bool available() { return g_available; }
    int max_cardinality() { return g_available ? 7 : 0; }

    int probe_wdl(const Position& pos, int& success) {
        (void)pos; success = 0; return INT_MIN;
        // return tb_probe_wdl(...);
    }

    int probe_dtz(const Position& pos, int& success) {
        (void)pos; success = 0; return INT_MIN;
    }

    Move probe_root(const Position& pos, int& score, int& success) {
        (void)pos; success = 0; score = 0; return MOVE_NONE;
    }
}