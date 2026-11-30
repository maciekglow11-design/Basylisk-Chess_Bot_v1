#include "eval.h"
#include "nnue.h"
#include <algorithm>
#include <cstdlib>

namespace Eval {
    int PieceValue[PIECE_TYPE_NB] = { 100, 320, 330, 500, 900, 0 };

    // Uproszczone PSQT (piece-square tables) – wartości dla białych
    static int PSQT[PIECE_TYPE_NB][64] = {};

    void init() {
        // Przykładowe tabele (można rozbudować)
        for (int i = 0; i < 64; ++i) {
            int r = i / 8, f = i % 8;
            PSQT[PAWN][i] = (r - 1) * 10 + (f >= 3 && f <= 4 ? 5 : 0);
            PSQT[KNIGHT][i] = 30 - std::abs(r - 4) * 5 - std::abs(f - 4) * 5;
            PSQT[BISHOP][i] = 20 - std::abs(r - 4) * 5;
            PSQT[ROOK][i] = 10 - std::abs(r - 4) * 2;
            PSQT[QUEEN][i] = 5;
            PSQT[KING][i] = (r < 2 ? 30 : 0) - std::abs(f - 4) * 10;
        }
    }

    static int evaluate_pawns(const Position& pos, Color c) {
        int score = 0;
        Bitboard pawns = pos.pieces(PAWN, c);
        while (pawns) {
            Square s = pop_lsb(pawns);
            int r = s / 8, f = s % 8;
            // Pionki wolne
            Bitboard front = 0;
            if (c == WHITE) {
                for (int rr = r + 1; rr < 8; ++rr) front |= 0xFFULL << (rr * 8);
            } else {
                for (int rr = r - 1; rr >= 0; --rr) front |= 0xFFULL << (rr * 8);
            }
            const Bitboard adjacent_files =
                (f > 0 ? 0x0101010101010101ULL << (f - 1) : 0)
              | (0x0101010101010101ULL << f)
              | (f < 7 ? 0x0101010101010101ULL << (f + 1) : 0);
            const bool passed = !(pos.pieces(PAWN, ~c) & front & adjacent_files);
            if (passed) score += 20 + (c == WHITE ? r : 7 - r) * 10;
            // Izolowane
            Bitboard adj = 0;
            if (f > 0) adj |= 0x0101010101010101ULL << (f - 1);
            if (f < 7) adj |= 0x0101010101010101ULL << (f + 1);
            if (!(pos.pieces(PAWN, c) & adj)) score -= 15;
        }
        return score;
    }

    static int evaluate_mobility(const Position& pos, Color c) {
        int score = 0;
        Bitboard occ = pos.occupancy();
        for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN}) {
            Bitboard pieces = pos.pieces(pt, c);
            while (pieces) {
                Square s = pop_lsb(pieces);
                score += popcount(pos.attacks_from(pt, s, occ) & ~pos.pieces(c)) * 2;
            }
        }
        return score;
    }

    int evaluate(const Position& pos) {
        // Sieć NNUE (plik eval.nnue) ma pierwszeństwo; heurystyka poniżej
        // działa tylko wtedy, gdy sieć nie jest wczytana.
        if (NNUE::is_loaded())
            return NNUE::evaluate(pos);

        int score[2] = {0, 0};
        for (Color c : {WHITE, BLACK}) {
            for (int p = PAWN; p <= KING; ++p) {
                const PieceType pt = PieceType(p);
                Bitboard b = pos.pieces(pt, c);
                while (b) {
                    Square s = pop_lsb(b);
                    int idx = (c == WHITE) ? s : (s ^ 56); // odbicie dla czarnych
                    score[c] += PieceValue[pt] + PSQT[pt][idx];
                }
            }
            score[c] += evaluate_pawns(pos, c);
            score[c] += evaluate_mobility(pos, c);
            // Bezpieczeństwo króla
            Square ksq = pos.king_square(c);
            int kr = ksq / 8;
            if (c == WHITE && kr < 2) score[c] += 20;
            if (c == BLACK && kr > 5) score[c] += 20;
            // Para gońców
            if (popcount(pos.pieces(BISHOP, c)) >= 2) score[c] += 30;
        }
        int eval = score[WHITE] - score[BLACK];
        return (pos.side_to_move() == WHITE) ? eval : -eval;
    }
}