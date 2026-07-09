#include "coach/eval.h"

#include <algorithm>
#include <mutex>

namespace coach {

namespace {

// ---- PeSTO tables (Ronald Friederich, Rofchade), as published on the Chess
// Programming Wiki. Laid out a8..h8 first (visual board order), White's view.
constexpr int MG_VALUE[6] = {82, 337, 365, 477, 1025, 0};
constexpr int EG_VALUE[6] = {94, 281, 297, 512, 936, 0};
constexpr int PHASE_INC[6] = {0, 1, 1, 2, 4, 0};

constexpr int MG_PST[6][64] = {
    {  0,   0,   0,   0,   0,   0,  0,   0,
      98, 134,  61,  95,  68, 126, 34, -11,
      -6,   7,  26,  31,  65,  56, 25, -20,
     -14,  13,   6,  21,  23,  12, 17, -23,
     -27,  -2,  -5,  12,  17,   6, 10, -25,
     -26,  -4,  -4, -10,   3,   3, 33, -12,
     -35,  -1, -20, -23, -15,  24, 38, -22,
       0,   0,   0,   0,   0,   0,  0,   0},
    {-167, -89, -34, -49,  61, -97, -15, -107,
      -73, -41,  72,  36,  23,  62,   7,  -17,
      -47,  60,  37,  65,  84, 129,  73,   44,
       -9,  17,  19,  53,  37,  69,  18,   22,
      -13,   4,  16,  13,  28,  19,  21,   -8,
      -23,  -9,  12,  10,  19,  17,  25,  -16,
      -29, -53, -12,  -3,  -1,  18, -14,  -19,
     -105, -21, -58, -33, -17, -28, -19,  -23},
    {-29,   4, -82, -37, -25, -42,   7,  -8,
     -26,  16, -18, -13,  30,  59,  18, -47,
     -16,  37,  43,  40,  35,  50,  37,  -2,
      -4,   5,  19,  50,  37,  37,   7,  -2,
      -6,  13,  13,  26,  34,  12,  10,   4,
       0,  15,  15,  15,  14,  27,  18,  10,
       4,  15,  16,   0,   7,  21,  33,   1,
     -33,  -3, -14, -21, -13, -12, -39, -21},
    { 32,  42,  32,  51, 63,  9,  31,  43,
      27,  32,  58,  62, 80, 67,  26,  44,
      -5,  19,  26,  36, 17, 45,  61,  16,
     -24, -11,   7,  26, 24, 35,  -8, -20,
     -36, -26, -12,  -1,  9, -7,   6, -23,
     -45, -25, -16, -17,  3,  0,  -5, -33,
     -44, -16, -20,  -9, -1, 11,  -6, -71,
     -19, -13,   1,  17, 16,  7, -37, -26},
    {-28,   0,  29,  12,  59,  44,  43,  45,
     -24, -39,  -5,   1, -16,  57,  28,  54,
     -13, -17,   7,   8,  29,  56,  47,  57,
     -27, -27, -16, -16,  -1,  17,  -2,   1,
      -9, -26,  -9, -10,  -2,  -4,   3,  -3,
     -14,   2, -11,  -2,  -5,   2,  14,   5,
     -35,  -8,  11,   2,   8,  15,  -3,   1,
      -1, -18,  -9,  10, -15, -25, -31, -50},
    {-65,  23,  16, -15, -56, -34,   2,  13,
      29,  -1, -20,  -7,  -8,  -4, -38, -29,
      -9,  24,   2, -16, -20,   6,  22, -22,
     -17, -20, -12, -27, -30, -25, -14, -36,
     -49,  -1, -27, -39, -46, -44, -33, -51,
     -14, -14, -22, -46, -44, -30, -15, -27,
       1,   7,  -8, -64, -43, -16,   9,   8,
     -15,  36,  12, -54,   8, -28,  24,  14},
};

constexpr int EG_PST[6][64] = {
    {  0,   0,   0,   0,   0,   0,   0,   0,
     178, 173, 158, 134, 147, 132, 165, 187,
      94, 100,  85,  67,  56,  53,  82,  84,
      32,  24,  13,   5,  -2,   4,  17,  17,
      13,   9,  -3,  -7,  -7,  -8,   3,  -1,
       4,   7,  -6,   1,   0,  -5,  -1,  -8,
      13,   8,   8,  10,  13,   0,   2,  -7,
       0,   0,   0,   0,   0,   0,   0,   0},
    {-58, -38, -13, -28, -31, -27, -63, -99,
     -25,  -8, -25,  -2,  -9, -25, -24, -52,
     -24, -20,  10,   9,  -1,  -9, -19, -41,
     -17,   3,  22,  22,  22,  11,   8, -18,
     -18,  -6,  16,  25,  16,  17,   4, -18,
     -23,  -3,  -1,  15,  10,  -3, -20, -22,
     -42, -20, -10,  -5,  -2, -20, -23, -44,
     -29, -51, -23, -15, -22, -18, -50, -64},
    {-14, -21, -11,  -8, -7,  -9, -17, -24,
      -8,  -4,   7, -12, -3, -13,  -4, -14,
       2,  -8,   0,  -1, -2,   6,   0,   4,
      -3,   9,  12,   9, 14,  10,   3,   2,
      -6,   3,  13,  19,  7,  10,  -3,  -9,
     -12,  -3,   8,  10, 13,   3,  -7, -15,
     -14, -18,  -7,  -1,  4,  -9, -15, -27,
     -23,  -9, -23,  -5, -9, -16,  -5, -17},
    { 13, 10, 18, 15, 12,  12,   8,   5,
      11, 13, 13, 11, -3,   3,   8,   3,
       7,  7,  7,  5,  4,  -3,  -5,  -3,
       4,  3, 13,  1,  2,   1,  -1,   2,
       3,  5,  8,  4, -5,  -6,  -8, -11,
      -4,  0, -5, -1, -7, -12,  -8, -16,
      -6, -6,  0,  2, -9,  -9, -11,  -3,
      -9,  2,  3, -1, -5, -13,   4, -20},
    { -9,  22,  22,  27,  27,  19,  10,  20,
     -17,  20,  32,  41,  58,  25,  30,   0,
     -20,   6,   9,  49,  47,  35,  19,   9,
       3,  22,  24,  45,  57,  40,  57,  36,
     -18,  28,  19,  47,  31,  34,  39,  23,
     -16, -27,  15,   6,   9,  17,  10,   5,
     -22, -23, -30, -16, -16, -23, -36, -32,
     -33, -28, -22, -43,  -5, -32, -20, -41},
    {-74, -35, -18, -18, -11,  15,   4, -17,
     -12,  17,  14,  17,  17,  38,  23,  11,
      10,  17,  23,  15,  20,  45,  44,  13,
      -8,  22,  24,  27,  26,  33,  26,   3,
     -18,  -4,  21,  24,  27,  23,   9, -11,
     -19,  -3,  11,  21,  23,  16,   7,  -9,
     -27, -11,   4,  13,  14,   4,  -5, -17,
     -53, -34, -21, -11, -28, -14, -24, -43},
};

// Combined value+PST per piece and square in our a1=0 indexing.
int mg_table[12][64], eg_table[12][64];

void init_tables() {
    static std::once_flag flag;
    std::call_once(flag, [] {
        for (int pt = 0; pt < 6; ++pt)
            for (int s = 0; s < 64; ++s) {
                // Table index 0 is a8. A white piece on s (a1=0) reads index s^56;
                // a black piece reads index s (the board mirrored).
                mg_table[pt][s] = MG_VALUE[pt] + MG_PST[pt][s ^ 56];
                eg_table[pt][s] = EG_VALUE[pt] + EG_PST[pt][s ^ 56];
                mg_table[pt + 6][s] = MG_VALUE[pt] + MG_PST[pt][s];
                eg_table[pt + 6][s] = EG_VALUE[pt] + EG_PST[pt][s];
            }
    });
}

// ---- Extra terms. Kept deliberately small: PeSTO was tuned without them.
struct Score {
    int mg = 0, eg = 0;
    Score& operator+=(Score o) { mg += o.mg; eg += o.eg; return *this; }
    Score& operator-=(Score o) { mg -= o.mg; eg -= o.eg; return *this; }
};
Score S(int mg, int eg) { return {mg, eg}; }

// Per reachable square, centred on a typical count so the term averages ~0.
constexpr int MOB_MG[6] = {0, 4, 4, 2, 1, 0};
constexpr int MOB_EG[6] = {0, 4, 4, 3, 2, 0};
constexpr int MOB_CENTRE[6] = {0, 4, 6, 7, 13, 0};

constexpr int PASSED_MG[8] = {0, 0, 5, 10, 20, 35, 55, 0};
constexpr int PASSED_EG[8] = {0, 5, 10, 20, 40, 70, 110, 0};
const Score DOUBLED = S(-8, -18);
const Score ISOLATED = S(-10, -12);
const Score BISHOP_PAIR = S(25, 50);
const Score TEMPO = S(10, 5);
constexpr int SHIELD_BONUS = 12;
constexpr int ATTACK_WEIGHT[6] = {0, 2, 2, 3, 5, 0};

Bitboard forward_files(Color c, int s) {  // squares ahead of s on its file and both neighbours
    Bitboard files = file_bb(s) | ((file_bb(s) & ~FILE_H) << 1) | ((file_bb(s) & ~FILE_A) >> 1);
    Bitboard ahead = 0;
    if (c == WHITE)
        for (int r = rank_of(s) + 1; r < 8; ++r) ahead |= RANK_1 << (8 * r);
    else
        for (int r = rank_of(s) - 1; r >= 0; --r) ahead |= RANK_1 << (8 * r);
    return files & ahead;
}

Bitboard pawn_attacks_bb(Color c, Bitboard pawns) {
    return c == WHITE ? ((pawns & ~FILE_A) << 7) | ((pawns & ~FILE_H) << 9)
                      : ((pawns & ~FILE_A) >> 9) | ((pawns & ~FILE_H) >> 7);
}

Score pawn_structure(const Position& pos, Color us) {
    Score s;
    const Bitboard ours = pos.pieces(us, PAWN), theirs = pos.pieces(~us, PAWN);
    for (int f = 0; f < 8; ++f) {
        int n = popcount(ours & (FILE_A << f));
        if (n > 1) s += S(DOUBLED.mg * (n - 1), DOUBLED.eg * (n - 1));
        if (n) {
            Bitboard adj = ((f > 0) ? FILE_A << (f - 1) : 0) | ((f < 7) ? FILE_A << (f + 1) : 0);
            if (!(ours & adj)) s += S(ISOLATED.mg * n, ISOLATED.eg * n);
        }
    }
    for (Bitboard b = ours; b;) {
        int sq = pop_lsb(b);
        if (!(forward_files(us, sq) & theirs)) {
            int r = rank_of(relative_square(us, sq));
            s += S(PASSED_MG[r], PASSED_EG[r]);
        }
    }
    return s;
}

Score mobility_and_king_attack(const Position& pos, Color us, int& attack_units) {
    Score s;
    const Color them = ~us;
    const Bitboard occ = pos.occupancy();
    const Bitboard safe = ~pos.occupancy(us) & ~pawn_attacks_bb(them, pos.pieces(them, PAWN));
    const int ksq = pos.king_square(them);
    const Bitboard king_zone = attacks::king(ksq) | square_bb(ksq);
    int attackers = 0;
    attack_units = 0;
    for (PieceType pt : {KNIGHT, BISHOP, ROOK, QUEEN}) {
        for (Bitboard b = pos.pieces(us, pt); b;) {
            int sq = pop_lsb(b);
            Bitboard att = attacks::piece(pt, sq, occ);
            int mob = popcount(att & safe) - MOB_CENTRE[pt];
            s += S(MOB_MG[pt] * mob, MOB_EG[pt] * mob);
            if (Bitboard z = att & king_zone) {
                ++attackers;
                attack_units += ATTACK_WEIGHT[pt] * popcount(z);
            }
        }
    }
    if (attackers < 2) attack_units = 0;  // one attacker alone is rarely dangerous
    return s;
}

int king_shield(const Position& pos, Color us) {
    const int ksq = pos.king_square(us);
    // Only meaningful for a castled-style king on the back two ranks.
    if (rank_of(relative_square(us, ksq)) > 1) return -SHIELD_BONUS;
    Bitboard files = file_bb(ksq) | ((file_bb(ksq) & ~FILE_H) << 1) | ((file_bb(ksq) & ~FILE_A) >> 1);
    Bitboard ranks = us == WHITE ? (RANK_2 | RANK_3) : (RANK_7 | RANK_6);
    return SHIELD_BONUS * std::min(3, popcount(pos.pieces(us, PAWN) & files & ranks));
}

int taper(Score s, int phase) { return (s.mg * phase + s.eg * (24 - phase)) / 24; }

}  // namespace

int game_phase(const Position& pos) {
    int phase = 0;
    for (int pt = KNIGHT; pt <= QUEEN; ++pt) phase += PHASE_INC[pt] * popcount(pos.pieces(PieceType(pt)));
    return std::min(phase, 24);  // early promotions can exceed 24
}

EvalTerms evaluate_terms(const Position& pos) {
    init_tables();
    EvalTerms t;
    t.phase = game_phase(pos);
    const int ph = t.phase;

    Score psqt;
    for (int p = 0; p < 12; ++p) {
        int sign = p < 6 ? 1 : -1;
        for (Bitboard b = pos.pieces(Piece(p)); b;) {
            int sq = pop_lsb(b);
            psqt.mg += sign * mg_table[p][sq];
            psqt.eg += sign * eg_table[p][sq];
        }
    }
    t.material_psqt = taper(psqt, ph);

    int units_w = 0, units_b = 0;
    Score mob = mobility_and_king_attack(pos, WHITE, units_w);
    mob -= mobility_and_king_attack(pos, BLACK, units_b);
    t.mobility = taper(mob, ph);

    Score pawns = pawn_structure(pos, WHITE);
    pawns -= pawn_structure(pos, BLACK);
    t.pawn_structure = taper(pawns, ph);

    // King safety is a middlegame concern: shield bonus minus a quadratic attack penalty.
    auto danger = [](int units) { return std::min(units * units / 2, 400); };
    Score ks = S(king_shield(pos, WHITE) - king_shield(pos, BLACK) - danger(units_b) + danger(units_w), 0);
    t.king_safety = taper(ks, ph);

    Score bp;
    if (popcount(pos.pieces(WHITE, BISHOP)) >= 2) bp += BISHOP_PAIR;
    if (popcount(pos.pieces(BLACK, BISHOP)) >= 2) bp -= BISHOP_PAIR;
    t.bishop_pair = taper(bp, ph);

    Score tempo = pos.side_to_move() == WHITE ? TEMPO : S(-TEMPO.mg, -TEMPO.eg);
    t.tempo = taper(tempo, ph);
    return t;
}

int evaluate(const Position& pos) {
    int v = evaluate_terms(pos).total();
    return pos.side_to_move() == WHITE ? v : -v;
}

}  // namespace coach
