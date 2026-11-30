#include "search.h"

#include "book.h"
#include "eval.h"
#include "movegen.h"
#include "params.h"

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

// ---------------------------------------------------------------------------
// Static exchange evaluation (SEE)
//
// see_sequence() returns, for the side to move on `to`, how much material it
// can win by continuing the capture sequence on that square (0 when it is
// better to decline). Each side is assumed to capture with its least valuable
// attacker. Pins are ignored, which is the usual approximation.
// ---------------------------------------------------------------------------
constexpr int SeeValue[PIECE_TYPE_NB] = { 100, 320, 330, 500, 900, 20000 };

int see_sequence(const Position& pos, Bitboard occupied, Square to, Color side,
                 int capturedValue) {
    const Bitboard attackers = pos.attackers_to(to, occupied) & occupied & pos.pieces(side);
    if (!attackers)
        return 0;

    PieceType pt = PAWN;
    while (pt < KING && !(attackers & pos.pieces(pt)))
        pt = PieceType(pt + 1);

    if (pt == KING) {
        // The king may only capture if the square is no longer defended.
        const Bitboard after = occupied ^ square_bb(pos.king_square(side));
        const Bitboard defenders = pos.attackers_to(to, after) & after & pos.pieces(~side);
        return defenders ? 0 : capturedValue;
    }

    const Square from = lsb(attackers & pos.pieces(pt));
    const Bitboard next = occupied ^ square_bb(from);
    const int continuation = see_sequence(pos, next, to, ~side, SeeValue[pt]);
    return std::max(0, capturedValue - continuation);
}

// Material balance of a capture, from the point of view of the side to move.
int see(const Position& pos, Move move) {
    if (move.flags() != FLAG_NONE || move.promo())
        return 0;
    const Piece victim = pos.piece_on(move.to());
    if (victim == NO_PIECE)
        return 0;
    const int captured = SeeValue[piece_type(victim)];
    const int attacker = SeeValue[piece_type(pos.piece_on(move.from()))];
    const Bitboard occupied =
        pos.occupancy() ^ square_bb(move.from()) ^ square_bb(move.to());
    return captured - see_sequence(pos, occupied, move.to(), ~pos.side_to_move(), attacker);
}

} // namespace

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

int Search::elapsed_ms() const {
    return int(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start_time).count());
}

int Search::time_for_move(const SearchLimits& limits, Color side) const {
    const int remaining = side == WHITE ? limits.wtime : limits.btime;
    const int increment = side == WHITE ? limits.winc : limits.binc;
    if (remaining <= 0)
        return 0;

    const int moves_to_go = limits.movestogo > 0 ? std::min(limits.movestogo, 50) : 30;
    const int allocation = remaining / moves_to_go + increment * 3 / 4;
    const int reserve = std::min(remaining / 20, 40 + increment / 2);
    return std::max(1, std::min(allocation, remaining - reserve));
}

bool Search::should_stop() {
    if (stop_flag.load(std::memory_order_relaxed))
        return true;
    if (use_time_limit && (nodes & 1023U) == 0 && elapsed_ms() >= hard_limit_ms) {
        stop_flag.store(true, std::memory_order_relaxed);
        return true;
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
            scores[i] = 2'000'000;
            continue;
        }

        const bool en_passant = move.flags() == FLAG_EN_PASSANT;
        const Piece victim = en_passant ? make_piece(~us, PAWN) : pos.piece_on(move.to());
        if (victim != NO_PIECE) {
            const int victim_value = SeeValue[piece_type(victim)];
            const int attacker_value = SeeValue[piece_type(pos.piece_on(move.from()))];
            const int mvv_lva = victim_value * 16 - attacker_value;
            scores[i] = see(pos, move) >= 0 ? 1'000'000 + mvv_lva : -100'000 + mvv_lva;
            continue;
        }
        if (move.promo()) {
            scores[i] = 900'000 + SeeValue[promotion_piece_type(move.promo())];
            continue;
        }
        if (move == stack->killers[0]) {
            scores[i] = 800'000;
            continue;
        }
        if (move == stack->killers[1]) {
            scores[i] = 799'000;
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
        return in_check ? 0 : Eval::evaluate(pos);

    int stand_pat = -VALUE_INFINITE;
    if (!in_check) {
        stand_pat = Eval::evaluate(pos);
        if (stand_pat >= beta)
            return stand_pat;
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

        if (!in_check && !move.promo()) {
            const bool en_passant = move.flags() == FLAG_EN_PASSANT;
            const Piece victim = en_passant ? make_piece(~pos.side_to_move(), PAWN)
                                            : pos.piece_on(move.to());
            if (victim == NO_PIECE)
                continue;
            // Delta pruning: the capture cannot possibly raise alpha.
            if (stand_pat + SeeValue[piece_type(victim)] + 200 < alpha)
                continue;
            // Skip captures that lose material in the exchange.
            if (see(pos, move) < 0)
                continue;
        }

        pos.make_move(move);
        const int score = -quiescence(pos, -beta, -alpha, ply + 1, stack + 1);
        pos.unmake_move(move);
        if (stop_flag.load(std::memory_order_relaxed))
            return 0;

        if (score >= beta)
            return score;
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
    if (ply > 0 && pos.is_draw())
        return 0;

    const bool in_check = pos.in_check();
    if (ply >= MAX_PLY - 1)
        return in_check ? 0 : Eval::evaluate(pos);

    // Mate distance pruning
    alpha = std::max(alpha, -VALUE_MATE + ply);
    beta = std::min(beta, VALUE_MATE - ply - 1);
    if (alpha >= beta)
        return alpha;

    if (in_check)
        ++depth; // check extension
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
    const bool improving = !in_check && ply >= 2 && static_eval > (stack - 2)->staticEval;

    // Razoring: drop straight into quiescence when we are far below alpha.
    if (!pv_node && !in_check && depth <= 3 && static_eval <= alpha - 350 - 200 * depth) {
        const int value = quiescence(pos, alpha, beta, ply, stack);
        if (value <= alpha)
            return value;
    }

    // Reverse futility pruning (static null move).
    if (!pv_node && !in_check && depth <= 7
        && static_eval - P.rfp_margin * (depth - (improving ? 1 : 0)) >= beta)
        return static_eval;

    // Null move pruning
    if (!pv_node && !in_check && depth >= 3 && static_eval >= beta
        && pos.halfmove_clock() < 99
        && (pos.pieces(KNIGHT) | pos.pieces(BISHOP) | pos.pieces(ROOK) | pos.pieces(QUEEN))) {
        const int reduction = P.nmp_base_r + depth / P.nmp_depth_div
                            + std::min(3, (static_eval - beta) / 200);
        pos.make_null_move();
        const int value = -negamax(pos, depth - reduction - 1, -beta, -beta + 1,
                                   ply + 1, false, stack + 1);
        pos.unmake_null_move();
        if (stop_flag.load(std::memory_order_relaxed))
            return 0;
        if (value >= beta)
            return value >= VALUE_MATE - MAX_PLY ? beta : value;
    }

    Move moves[MAX_MOVES];
    const int count = MoveGen::generate_legal(pos, moves);
    if (count == 0)
        return in_check ? -VALUE_MATE + ply : 0;
    score_moves(pos, moves, count, tt_move, stack);

    Move best_move = MOVE_NONE;
    int best_score = -VALUE_INFINITE;
    int move_count = 0;
    int quiets_tried = 0;

    for (int i = 0; i < count; ++i) {
        const Move move = moves[i];
        ++move_count;

        const bool is_capture = pos.piece_on(move.to()) != NO_PIECE
            || move.flags() == FLAG_EN_PASSANT;
        const bool is_quiet = !is_capture && !move.promo();
        if (is_quiet)
            ++quiets_tried;

        // Futility pruning and late move pruning for quiet moves.
        if (is_quiet && !in_check && !pv_node && depth <= 6 && quiets_tried > 1) {
            const int futility_margin = P.futility_base + P.futility_mult * depth;
            const bool late = quiets_tried > P.lmp_base + depth * depth;
            if ((static_eval + futility_margin <= alpha || late) && !pos.gives_check(move))
                continue;
        }

        pos.make_move(move);
        int score;
        if (move_count == 1) {
            score = -negamax(pos, depth - 1, -beta, -alpha, ply + 1,
                             pv_node, stack + 1);
        } else {
            int reduction = 0;
            if (is_quiet && depth >= 3 && move_count > 3 && !in_check) {
                reduction = P.lmr_base + int(std::log(double(depth))
                                             * std::log(double(move_count)) / P.lmr_log_div);
                if (pv_node)
                    --reduction;
                if (!improving)
                    ++reduction;
                reduction = std::clamp(reduction, 0, depth - 2);
            }
            score = -negamax(pos, depth - 1 - reduction, -alpha - 1, -alpha,
                             ply + 1, false, stack + 1);
            if (score > alpha && reduction > 0)
                score = -negamax(pos, depth - 1, -alpha - 1, -alpha,
                                 ply + 1, false, stack + 1);
            if (score > alpha && score < beta)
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
                    const int bonus = std::min(depth * depth * 16, 16384);
                    int& value = history[pos.side_to_move()][move.from()][move.to()];
                    value = std::clamp(value + bonus, -16384, 16384);
                    for (int j = 0; j < i; ++j) {
                        const Move other = moves[j];
                        if (pos.piece_on(other.to()) != NO_PIECE || other.promo()
                            || other.flags() == FLAG_EN_PASSANT)
                            continue;
                        int& penalty = history[pos.side_to_move()][other.from()][other.to()];
                        penalty = std::clamp(penalty - bonus, -16384, 16384);
                    }
                }
                break;
            }
        }
    }

    const int bound = best_score >= beta ? 2 : (best_score <= original_alpha ? 3 : 1);
    TT.store(pos.key(), depth, value_to_tt(best_score, ply), bound, best_move);
    return best_score;
}

void Search::iterative_deepening(Position& pos, int max_depth) {
    Stack stack[MAX_PLY + 2]{};
    int previous_score = 0;
    int completed_depth = 0;

    for (int depth = 1; depth <= max_depth; ++depth) {
        for (auto& frame : stack)
            frame = Stack{};

        int alpha = -VALUE_INFINITE;
        int beta = VALUE_INFINITE;
        if (depth >= 5 && completed_depth >= 4
            && std::abs(previous_score) < VALUE_MATE - MAX_PLY) {
            alpha = std::max(-VALUE_INFINITE, previous_score - P.aspiration_window);
            beta = std::min(VALUE_INFINITE, previous_score + P.aspiration_window);
        }

        int score = 0;
        int window = P.aspiration_window;
        bool failed = false;
        while (true) {
            score = negamax(pos, depth, alpha, beta, 0, true, stack);
            if (stop_flag.load(std::memory_order_relaxed)) {
                failed = true;
                break;
            }
            if (score <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = std::max(-VALUE_INFINITE, score - window);
            } else if (score >= beta) {
                beta = std::min(VALUE_INFINITE, score + window);
            } else {
                break;
            }
            window += window / 3 + 5;
        }
        if (failed)
            break;

        previous_score = score;
        completed_depth = depth;
        if (stack[0].pvLen > 0)
            best = stack[0].pv[0];

        const int elapsed = std::max(1, elapsed_ms());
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
        // Soft time limit: stop when the next iteration would overrun.
        if (use_time_limit && soft_limit_ms > 0 && elapsed >= soft_limit_ms && depth >= 4)
            break;
    }
}

void Search::go(const Position& position, const SearchLimits& limits, int threads) {
    (void)threads; // This build intentionally runs one search thread; the UCI option reflects that.
    stop_flag.store(false, std::memory_order_relaxed);
    nodes = 0;
    best = MOVE_NONE;
    start_time = std::chrono::steady_clock::now();
    soft_limit_ms = 0;
    hard_limit_ms = 0;
    use_time_limit = false;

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

    int max_depth = limits.depth > 0 ? std::min(limits.depth, MAX_PLY - 1) : MAX_PLY - 1;
    if (!limits.infinite && limits.movetime > 0) {
        use_time_limit = true;
        hard_limit_ms = limits.movetime;
    } else if (!limits.infinite && limits.depth <= 0) {
        const int allocation = time_for_move(limits, root.side_to_move());
        if (allocation > 0) {
            use_time_limit = true;
            soft_limit_ms = allocation;
            hard_limit_ms = std::min(allocation * 2, allocation + 50);
        }
    }

    iterative_deepening(root, max_depth);
}
