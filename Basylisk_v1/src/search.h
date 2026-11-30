#pragma once

#include "position.h"
#include "tt.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>

inline std::mutex UCIOutputMutex;

struct SearchLimits {
    int movetime = 0;
    int wtime = 0;
    int btime = 0;
    int winc = 0;
    int binc = 0;
    int movestogo = 0;
    int depth = 0;
    bool infinite = false;
};

class Search {
public:
    struct Stack {
        Move pv[MAX_PLY]{};
        int pvLen = 0;
        Move killers[2]{MOVE_NONE, MOVE_NONE};
        int staticEval = 0;
    };

    void init();
    void clear();
    void go(const Position& pos, const SearchLimits& limits, int threads = 1);
    void stop();
    Move best_move() const { return best; }
    void wait();

private:
    std::atomic<bool> stop_flag{false};
    Move best = MOVE_NONE;
    std::chrono::steady_clock::time_point start_time{};
    int soft_limit_ms = 0;
    int hard_limit_ms = 0;
    bool use_time_limit = false;
    uint64_t nodes = 0;
    int history[COLOR_NB][SQUARE_NB][SQUARE_NB]{};

    int time_for_move(const SearchLimits& limits, Color stm) const;
    int elapsed_ms() const;
    bool should_stop();
    void iterative_deepening(Position& pos, int max_depth);
    int negamax(Position& pos, int depth, int alpha, int beta, int ply,
                bool pv_node, Stack* stack);
    int quiescence(Position& pos, int alpha, int beta, int ply, Stack* stack);
    void score_moves(const Position& pos, Move* moves, int count, Move tt_move,
                     Stack* stack) const;
};
