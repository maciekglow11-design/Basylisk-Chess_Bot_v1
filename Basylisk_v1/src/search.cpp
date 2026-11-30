#include "search.h"

#include "book.h"
#include "eval.h"
#include "movegen.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>

namespace {

constexpr int VALUE_MATE = 30000;
constexpr int VALUE_INFINITE = 30001;

int value_to_tt(int value, int ply) {
    if (value > VALUE_MATE - MAX_PLY) return value + ply;
    if (value < -VALUE_MATE + MAX_PLY) return value - ply;
    return value;
}

int value_from_tt(int value, int ply) {
    if (value > VALUE_MATE - MAX_PLY) return value - ply;
    if (value < -VALUE_MATE + MAX_PLY) return value + ply;
    return value;
}

std::string move_to_uci(Move move) {
    if (!move) return {};
    std::string result;
    result += char('a' + move.from() % 8);
    result += char('1' + move.from() / 8);
    result += char('a' + move.to() % 8);
    result += char('1' + move.to() / 8);
    const char promotion = promotion_to_char(move.promo());
    if (promotion) result += promotion;
    return result;
}

}

void Search::init() {
    Eval::init();
    if (TT.empty())
        TT.resize(64);
    clear();
}

void Search::clear() {
    best = MOVE_NONE;
    nodes = 0;
    for (auto& color : history)
        for (auto& from : color)
            std::fill(std::begin(from), std::end(from), 0);
    stop_flag.store(false, std::memory_order_relaxed);
}

void Search::stop() {
    stop_flag.store(true, std::memory_order_relaxed);
}

void Search::wait() {}

int Search::time_for_move(const SearchLimits& limits, Color side) const {
    const int remaining = side == WHITE ? limits.wtime : limits.btime;
    const int increment = side == WHITE ? limits.winc : limits.binc;
    if (remaining <= 0)
        return 0;

    const int moves_to_go = limits.movestogo > 0 ? limits.movestogo : 30;
    const int allocation = remaining / moves_to_go + increment * 3 / 4;
    const int reserve = std::min(50, remaining / 10);
    return std::max(1, std::min(allocation, remaining - reserve));
}

bool Search::should_stop() {
    if (stop_flag.load(std::memory_order_relaxed))
        return true;
    if (use_time_limit && (nodes & 1023U) == 0) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start_time).count();
        if (elapsed >= hard_limit_ms) {
            stop_flag.store(true, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

void Search::score_moves(const Position& pos, Move* moves, int count, Move tt_move,
                         Stack* stack) const {
    int scores[MAX_MOVES];
    const Color us = pos.side_to_move();
    for (int i = 0; i < count; ++i) {
        const Move move = moves[i];
        if (move == tt_move) {
            scores[i] = 1'000'000;
            continue;
        }

        const Piece victim = move.flags() == FLAG_EN_PASSANT
            ? make_piece(~us, PAWN) : pos.piece_on(move.to());
        if (victim != NO_PIECE) {
            const Piece attacker = pos.piece_on(move.from());
            const int victim_value = Eval::PieceValue[piece_type(victim)];
            const int attacker_value = Eval::PieceValue[piece_type(attacker)];
            scores[i] = 500'000 + victim_value * 16 - attacker_value;
            continue;
        }
        if (move.promo()) {
            scores[i] = 400'000 + Eval::PieceValue[promotion_piece_type(move.promo())];
            continue;
        }
        if (move == stack->killers[0]) {
            scores[i] = 300'000;
            continue;
        }
        if (move == stack->killers[1]) {
            scores[i] = 299'000;
            continue;
        }
        scores[i] = history[us][move.from()][move.to()];
    }

    for (int i = 1; i < count; ++i) {
        const int score = scores[i];
        const Move move = moves[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < score) {
            scores[j + 1] = scores[j];
            moves[j + 1] = moves[j];
            --j;
        }
        scores[j + 1] = score;
        moves[j + 1] = move;
    }
}

int Search::quiescence(Position& pos, int alpha, int beta, int ply, Stack* stack) {
    if (should_stop())
        return 0;
    ++nodes;

    stack->pvLen = 0;
    if (ply > 0 && pos.is_draw())
        return 0;
    const bool in_check = pos.in_check();
    if (ply >= MAX_PLY - 1)
        return Eval::evaluate(pos);

    if (!in_check) {
        Move legal[MAX_MOVES];
        if (MoveGen::generate_legal(pos, legal) == 0)
            return 0;
    }

    int stand_pat = -VALUE_INFINITE;
    if (!in_check) {
        stand_pat = Eval::evaluate(pos);
        if (stand_pat >= beta)
            return beta;
        if (stand_pat > alpha)
            alpha = stand_pat;
    }

    Move moves[MAX_MOVES];
    const int count = MoveGen::generate_pseudo(pos, moves, !in_check);
    score_moves(pos, moves, count, MOVE_NONE, stack);
    int legal_count = 0;

    for (int i = 0; i < count; ++i) {
        const Move move = moves[i];
        if (!pos.legal(move))
            continue;
        ++legal_count;

        pos.make_move(move);
        const int score = -quiescence(pos, -beta, -alpha, ply + 1, stack + 1);
        pos.unmake_move(move);
        if (stop_flag.load(std::memory_order_relaxed))
            return 0;

        if (score >= beta)
            return beta;
        if (score > alpha) {
            alpha = score;
            stack->pv[0] = move;
            const int child_length = std::min(stack[1].pvLen, MAX_PLY - ply - 1);
            std::copy_n(stack[1].pv, child_length, stack->pv + 1);
            stack->pvLen = child_length + 1;
        }
    }

    if (in_check && legal_count == 0)
        return -VALUE_MATE + ply;
    return alpha;
}

int Search::negamax(Position& pos, int depth, int alpha, int beta, int ply,
                    bool pv_node, Stack* stack) {
    if (should_stop())
        return 0;
    ++nodes;

    stack->pvLen = 0;
    if (ply >= MAX_PLY - 1)
        return Eval::evaluate(pos);
    if (ply > 0 && pos.is_draw())
        return 0;

    const int mate_score = VALUE_MATE - ply;
    if (alpha < -mate_score) alpha = -mate_score;
    if (beta > mate_score) beta = mate_score;
    if (alpha >= beta)
        return alpha;

    const bool in_check = pos.in_check();
    if (in_check)
        ++depth;
    if (depth <= 0)
        return quiescence(pos, alpha, beta, ply, stack);

    const int original_alpha = alpha;
    bool tt_found = false;
    TTEntry* entry = TT.probe(pos.key(), tt_found);
    const Move tt_move = tt_found ? Move(entry->move) : MOVE_NONE;
    if (!pv_node && tt_found && entry->depth >= depth) {
        const int value = value_from_tt(entry->value, ply);
        if (entry->bound == 1)
            return value;
        if (entry->bound == 2 && value >= beta)
            return value;
        if (entry->bound == 3 && value <= alpha)
            return value;
    }

    const int static_eval = Eval::evaluate(pos);
    stack->staticEval = static_eval;

    if (!pv_node && !in_check && depth >= 3 && static_eval >= beta
        && pos.halfmove_clock() < 99
        && (pos.pieces(KNIGHT) | pos.pieces(BISHOP) | pos.pieces(ROOK) | pos.pieces(QUEEN))) {
        pos.make_null_move();
        const int reduction = 2 + depth / 4;
        const int score = -negamax(pos, depth - reduction - 1, -beta, -beta + 1,
                                   ply + 1, false, stack + 1);
        pos.unmake_null_move();
        if (stop_flag.load(std::memory_order_relaxed))
            return 0;
        if (score >= beta)
            return score;
    }

    Move moves[MAX_MOVES];
    const int count = MoveGen::generate_legal(pos, moves);
    if (count == 0)
        return in_check ? -VALUE_MATE + ply : 0;
    score_moves(pos, moves, count, tt_move, stack);

    Move best_move = MOVE_NONE;
    int best_score = -VALUE_INFINITE;
    int move_count = 0;
    for (int i = 0; i < count; ++i) {
        const Move move = moves[i];
        ++move_count;
        const Piece moving_piece = pos.piece_on(move.from());
        const bool is_capture = pos.piece_on(move.to()) != NO_PIECE
            || move.flags() == FLAG_EN_PASSANT;
        const bool is_quiet = !is_capture && !move.promo();

        pos.make_move(move);
        int score;
        if (move_count == 1) {
            score = -negamax(pos, depth - 1, -beta, -alpha, ply + 1,
                             pv_node, stack + 1);
        } else {
            score = -negamax(pos, depth - 1, -alpha - 1, -alpha, ply + 1,
                             false, stack + 1);
            if (!stop_flag.load(std::memory_order_relaxed) && score > alpha && score < beta)
                score = -negamax(pos, depth - 1, -beta, -alpha, ply + 1,
                                 pv_node, stack + 1);
        }
        pos.unmake_move(move);

        if (stop_flag.load(std::memory_order_relaxed))
            return 0;

        if (score > best_score) {
            best_score = score;
            best_move = move;
        }
        if (score > alpha) {
            alpha = score;
            stack->pv[0] = move;
            const int child_length = std::min(stack[1].pvLen, MAX_PLY - ply - 1);
            std::copy_n(stack[1].pv, child_length, stack->pv + 1);
            stack->pvLen = child_length + 1;

            if (alpha >= beta) {
                if (is_quiet) {
                    if (stack->killers[0] != move) {
                        stack->killers[1] = stack->killers[0];
                        stack->killers[0] = move;
                    }
                    int& value = history[pos.side_to_move()][move.from()][move.to()];
                    value = std::clamp(value + depth * depth, -16384, 16384);
                }
                break;
            }
        } else if (is_quiet) {
            int& value = history[pos.side_to_move()][move.from()][move.to()];
            value = std::clamp(value - depth, -16384, 16384);
        }

        (void)moving_piece;
    }

    const int bound = best_score >= beta ? 2 : (best_score <= original_alpha ? 3 : 1);
    TT.store(pos.key(), depth, value_to_tt(best_score, ply), bound, best_move);
    return best_score;
}

void Search::iterative_deepening(Position& pos, int max_depth) {
    Stack stack[MAX_PLY + 2]{};
    for (int depth = 1; depth <= max_depth; ++depth) {
        for (auto& frame : stack)
            frame = Stack{};

        const int score = negamax(pos, depth, -VALUE_INFINITE, VALUE_INFINITE,
                                  0, true, stack);
        if (stop_flag.load(std::memory_order_relaxed))
            break;

        if (stack[0].pvLen > 0)
            best = stack[0].pv[0];

        const auto elapsed = std::max<int64_t>(1,
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start_time).count());
        const uint64_t nps = nodes * 1000 / uint64_t(elapsed);

        std::ostringstream line;
        line << "info depth " << depth << " score ";
        if (std::abs(score) > VALUE_MATE - MAX_PLY) {
            const int plies = VALUE_MATE - std::abs(score);
            const int mate = (plies + 1) / 2 * (score > 0 ? 1 : -1);
            line << "mate " << mate;
        } else {
            line << "cp " << score;
        }
        line << " nodes " << nodes << " time " << elapsed << " nps " << nps << " pv";
        for (int i = 0; i < stack[0].pvLen; ++i) {
            const std::string move = move_to_uci(stack[0].pv[i]);
            if (move.empty()) break;
            line << ' ' << move;
        }
        {
            std::lock_guard<std::mutex> lock(UCIOutputMutex);
            std::cout << line.str() << std::endl;
        }

        if (std::abs(score) > VALUE_MATE - MAX_PLY)
            break;
        if (use_time_limit && elapsed >= hard_limit_ms * 3 / 5)
            break;
    }
}

void Search::go(const Position& position, const SearchLimits& limits, int threads) {
    (void)threads; // This build intentionally runs one search thread; the UCI option reflects that.
    stop_flag.store(false, std::memory_order_relaxed);
    nodes = 0;
    best = MOVE_NONE;
    start_time = std::chrono::steady_clock::now();

    Position root = position;
    Move legal[MAX_MOVES];
    const int legal_count = MoveGen::generate_legal(root, legal);
    if (legal_count == 0)
        return;
    best = legal[0];

    // Ruch z książki Polyglot (jeśli wczytana i włączona opcją OwnBook).
    if (Book::enabled()) {
        const Move book_move = Book::probe(root);
        if (book_move) {
            best = book_move;
            std::lock_guard<std::mutex> lock(UCIOutputMutex);
            std::cout << "info string book move " << move_to_uci(book_move) << std::endl;
            return;
        }
    }

    use_time_limit = false;
    hard_limit_ms = 0;
    int max_depth = limits.depth > 0 ? std::min(limits.depth, MAX_PLY - 1) : MAX_PLY - 1;
    if (!limits.infinite && limits.movetime > 0) {
        use_time_limit = true;
        hard_limit_ms = limits.movetime;
    } else if (!limits.infinite && limits.depth <= 0) {
        const int allocation = time_for_move(limits, root.side_to_move());
        if (allocation > 0) {
            use_time_limit = true;
            hard_limit_ms = allocation;
        }
    }

    iterative_deepening(root, max_depth);
}
