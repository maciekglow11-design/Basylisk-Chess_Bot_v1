// perft.cpp
#include "perft.h"
#include "movegen.h"
#include "uci.h"
#include <iostream>
#include <stdexcept>

uint64_t perft(Position& pos, int depth) {
    if (depth == 0) return 1;
    if (depth < 0) return 0;
    Move moves[MAX_MOVES];
    int n = MoveGen::generate_legal(pos, moves);
    if (depth == 1) return n;
    uint64_t nodes = 0;
    for (int i = 0; i < n; ++i) {
        pos.make_move(moves[i]);
        nodes += perft(pos, depth - 1);
        pos.unmake_move(moves[i]);
    }
    return nodes;
}

void run_perft_suite() {
    struct Test { const char* fen; int depth; uint64_t expected; };
    const Test tests[] = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609ULL},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603ULL},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624ULL},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333ULL},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487ULL},
        {"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4, 3894594ULL},
    };

    std::cout << "Running perft suite...\n";
    for (const auto& t : tests) {
        Position pos;
        if (!pos.set_fen(t.fen))
            throw std::runtime_error("Invalid FEN in perft test");
        const std::string initial_fen = pos.fen();
        const uint64_t initial_key = pos.key();
        uint64_t got = perft(pos, t.depth);
        std::cout << "depth " << t.depth << ": " << got
                  << (got == t.expected ? " OK" : " FAIL (expected " + std::to_string(t.expected) + ")")
                  << "\n";
        if (got != t.expected)
            throw std::runtime_error("Perft mismatch");
        if (pos.fen() != initial_fen || pos.key() != initial_key)
            throw std::runtime_error("Position was not restored after perft");
    }

    Position parsed;
    if (!UCI::handle_position("position startpos moves e2e4 d7d5 e4d5", parsed))
        throw std::runtime_error("UCI move parsing failed");
    if (parsed.side_to_move() != BLACK || parsed.piece_on(SQ_D5) != W_PAWN)
        throw std::runtime_error("UCI move application failed");
    const std::string before_invalid_fen = parsed.fen();
    if (UCI::handle_position("position startpos moves e2e5", parsed)
        || parsed.fen() != before_invalid_fen)
        throw std::runtime_error("Invalid UCI position was not rejected safely");

    const Move castle_encoding(SQ_E1, SQ_G1, 0, FLAG_CASTLE);
    const Move double_encoding(SQ_E2, SQ_E4, 0, FLAG_DOUBLE_PAWN);
    if (castle_encoding.flags() != FLAG_CASTLE || double_encoding.flags() != FLAG_DOUBLE_PAWN)
        throw std::runtime_error("Move flags do not round-trip");

    std::cout << "All perft tests passed.\n";
}