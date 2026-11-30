#include "bitboard.h"
#include "eval.h"
#include "perft.h"
#include "uci.h"
#include <string>

int main(int argc, char** argv) {
    Bitboards::init();
    Eval::init();
    if (argc > 1 && std::string(argv[1]) == "--perft") {
        run_perft_suite();
        return 0;
    }
    UCI::loop();
    return 0;
}