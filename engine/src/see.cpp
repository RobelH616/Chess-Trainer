#include "coach/see.h"

#include <algorithm>

#include "coach/eval.h"

namespace coach {

namespace {

// Least valuable piece of `side` in `attackers`; returns its bitboard (or 0).
Bitboard least_valuable(const Position& pos, Bitboard attackers, Color side, int& value) {
    for (int pt = PAWN; pt <= KING; ++pt) {
        Bitboard b = attackers & pos.pieces(side, PieceType(pt));
        if (b) {
            value = PIECE_VALUE[pt];
            return b & (0 - b);  // isolate lowest bit
        }
    }
    return 0;
}

// Swap algorithm (Chess Programming Wiki, "SEE - The Swap Algorithm").
int swap_exchange(const Position& pos, int from, int to, Color mover, int first_gain,
                  int attacker_value, Bitboard occ) {
    int gain[40];
    int d = 0;
    gain[0] = first_gain;
    const Bitboard diag = pos.pieces(BISHOP) | pos.pieces(QUEEN);
    const Bitboard straight = pos.pieces(ROOK) | pos.pieces(QUEEN);
    Bitboard attackers = pos.attackers_to(to, occ) & occ;
    Bitboard from_bb = square_bb(from);
    Color side = mover;
    int value = attacker_value;

    do {
        ++d;
        gain[d] = value - gain[d - 1];  // speculative: opponent recaptures the piece just moved
        if (std::max(-gain[d - 1], gain[d]) < 0) break;
        occ ^= from_bb;
        // Removing a piece can reveal a slider behind it (x-ray).
        attackers |= (attacks::bishop(to, occ) & diag) | (attacks::rook(to, occ) & straight);
        attackers &= occ;
        side = ~side;
        from_bb = least_valuable(pos, attackers, side, value);
    } while (from_bb && d < 38);

    while (--d) gain[d - 1] = -std::max(-gain[d - 1], gain[d]);
    return gain[0];
}

}  // namespace

int see(const Position& pos, Move m) {
    if (m.is_castle()) return 0;
    const int from = m.from(), to = m.to();
    const Piece mover = pos.piece_on(from);
    Bitboard occ = pos.occupancy();
    int captured = 0;
    if (m.is_ep()) {
        captured = PIECE_VALUE[PAWN];
        occ ^= square_bb(to + (color_of(mover) == WHITE ? -8 : 8));
    } else if (pos.piece_on(to) != NO_PIECE) {
        captured = PIECE_VALUE[type_of(pos.piece_on(to))];
    }
    int attacker_value = PIECE_VALUE[type_of(mover)];
    if (m.is_promotion()) {
        captured += PIECE_VALUE[m.promotion_type()] - PIECE_VALUE[PAWN];
        attacker_value = PIECE_VALUE[m.promotion_type()];
    }
    return swap_exchange(pos, from, to, color_of(mover), captured, attacker_value, occ);
}

int see_square_threat(const Position& pos, int sq) {
    const Piece victim = pos.piece_on(sq);
    if (victim == NO_PIECE) return 0;
    const Color them = ~color_of(victim);
    const Bitboard occ = pos.occupancy();
    int value = 0;
    Bitboard first = least_valuable(pos, pos.attackers_to(sq, occ) & pos.occupancy(them), them, value);
    if (!first) return 0;
    int gain = swap_exchange(pos, lsb(first), sq, them, PIECE_VALUE[type_of(victim)], value, occ);
    return std::max(0, gain);
}

}  // namespace coach
