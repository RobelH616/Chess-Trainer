#pragma once
// Bitboard helpers and attack generation.
//
// Leaper attacks (pawn, knight, king) come from precomputed tables. Slider
// attacks use "fancy" magic bitboards; the original ray-loop implementation is
// kept as *_slow, both as the source the magic tables are built from and as a
// reference the tests compare against.
#include <bit>
#include "coach/types.h"

namespace coach {

constexpr Bitboard FILE_A = 0x0101010101010101ULL;
constexpr Bitboard FILE_H = FILE_A << 7;
constexpr Bitboard RANK_1 = 0xFFULL;
constexpr Bitboard RANK_2 = RANK_1 << 8;
constexpr Bitboard RANK_3 = RANK_1 << 16;
constexpr Bitboard RANK_4 = RANK_1 << 24;
constexpr Bitboard RANK_5 = RANK_1 << 32;
constexpr Bitboard RANK_6 = RANK_1 << 40;
constexpr Bitboard RANK_7 = RANK_1 << 48;
constexpr Bitboard RANK_8 = RANK_1 << 56;

constexpr Bitboard square_bb(int s) { return 1ULL << s; }
constexpr Bitboard file_bb(int s) { return FILE_A << file_of(s); }
constexpr Bitboard rank_bb(int s) { return RANK_1 << (8 * rank_of(s)); }

inline int popcount(Bitboard b) { return std::popcount(b); }
inline int lsb(Bitboard b) { return std::countr_zero(b); }
inline int msb(Bitboard b) { return 63 - std::countl_zero(b); }
inline int pop_lsb(Bitboard& b) {
    int s = lsb(b);
    b &= b - 1;
    return s;
}
inline bool more_than_one(Bitboard b) { return b & (b - 1); }

namespace attacks {

void init();  // idempotent; must run before any lookup

extern Bitboard PAWN[2][64];
extern Bitboard KNIGHT[64];
extern Bitboard KING[64];
extern Bitboard BETWEEN[64][64];  // squares strictly between two aligned squares
extern Bitboard LINE[64][64];     // full line through two aligned squares (0 if not aligned)

struct Magic {
    Bitboard mask;
    Bitboard magic;
    Bitboard* table;
    int shift;
    unsigned index(Bitboard occ) const { return unsigned(((occ & mask) * magic) >> shift); }
};
extern Magic ROOK_MAGICS[64];
extern Magic BISHOP_MAGICS[64];

inline Bitboard pawn(Color c, int s) { return PAWN[c][s]; }
inline Bitboard knight(int s) { return KNIGHT[s]; }
inline Bitboard king(int s) { return KING[s]; }
inline Bitboard bishop(int s, Bitboard occ) {
    const Magic& m = BISHOP_MAGICS[s];
    return m.table[m.index(occ)];
}
inline Bitboard rook(int s, Bitboard occ) {
    const Magic& m = ROOK_MAGICS[s];
    return m.table[m.index(occ)];
}
inline Bitboard queen(int s, Bitboard occ) { return bishop(s, occ) | rook(s, occ); }
Bitboard piece(PieceType pt, int s, Bitboard occ);  // non-pawn attacks

// Reference ray-loop implementations.
Bitboard bishop_slow(int s, Bitboard occ);
Bitboard rook_slow(int s, Bitboard occ);

}  // namespace attacks

std::string bitboard_to_string(Bitboard b);

}  // namespace coach
