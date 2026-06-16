#include "coach/bitboard.h"

#include <cstdlib>
#include <mutex>
#include <vector>

namespace coach {

std::string square_name(int s) {
    if (s < 0 || s >= 64) return "-";
    return std::string{char('a' + file_of(s)), char('1' + rank_of(s))};
}

int parse_square(const std::string& s) {
    if (s.size() != 2 || s[0] < 'a' || s[0] > 'h' || s[1] < '1' || s[1] > '8') return NO_SQUARE;
    return make_square(s[0] - 'a', s[1] - '1');
}

std::string move_to_uci(Move m) {
    if (m.is_null()) return "0000";
    std::string out = square_name(m.from()) + square_name(m.to());
    if (m.is_promotion()) out += "nbrq"[m.promotion_type() - KNIGHT];
    return out;
}

std::string bitboard_to_string(Bitboard b) {
    std::string out;
    for (int r = 7; r >= 0; --r) {
        for (int f = 0; f < 8; ++f) out += (b & square_bb(make_square(f, r))) ? "X " : ". ";
        out += '\n';
    }
    return out;
}

namespace attacks {

Bitboard PAWN[2][64];
Bitboard KNIGHT[64];
Bitboard KING[64];
Bitboard BETWEEN[64][64];
Bitboard LINE[64][64];
Magic ROOK_MAGICS[64];
Magic BISHOP_MAGICS[64];

namespace {

Bitboard rook_table[0x19000];   // 102400 entries: sum over squares of 2^bits
Bitboard bishop_table[0x1480];  // 5248 entries

// Step from s by (df, dr); returns 0 if that leaves the board.
Bitboard step(int s, int df, int dr) {
    int f = file_of(s) + df, r = rank_of(s) + dr;
    return (f >= 0 && f < 8 && r >= 0 && r < 8) ? square_bb(make_square(f, r)) : 0;
}

Bitboard ray_attacks(int s, Bitboard occ, const int (*dirs)[2]) {
    Bitboard result = 0;
    for (int d = 0; d < 4; ++d) {
        int f = file_of(s), r = rank_of(s);
        while (true) {
            f += dirs[d][0];
            r += dirs[d][1];
            if (f < 0 || f > 7 || r < 0 || r > 7) break;
            Bitboard b = square_bb(make_square(f, r));
            result |= b;
            if (occ & b) break;
        }
    }
    return result;
}

constexpr int ROOK_DIRS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
constexpr int BISHOP_DIRS[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

// xorshift64* — deterministic so magic search is reproducible.
struct Rng {
    uint64_t s;
    uint64_t next() {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        return s * 2685821657736338717ULL;
    }
    uint64_t sparse() { return next() & next() & next(); }
};

void init_magics(Bitboard* table, Magic* magics, Bitboard (*slow)(int, Bitboard)) {
    std::vector<Bitboard> occupancy(4096), reference(4096);
    std::vector<int> epoch(4096, 0);
    int attempt = 0;
    Rng rng{0x9E3779B97F4A7C15ULL};

    for (int s = 0; s < 64; ++s) {
        Magic& m = magics[s];
        // Edge squares never change the attack set, so they are left out of the mask.
        Bitboard edges = ((RANK_1 | RANK_8) & ~rank_bb(s)) | ((FILE_A | FILE_H) & ~file_bb(s));
        m.mask = slow(s, 0) & ~edges;
        m.shift = 64 - popcount(m.mask);
        m.table = s == 0 ? table : magics[s - 1].table + (1u << (64 - magics[s - 1].shift));

        // Enumerate every subset of the mask (Carry-Rippler trick).
        int size = 0;
        Bitboard b = 0;
        do {
            occupancy[size] = b;
            reference[size] = slow(s, b);
            ++size;
            b = (b - m.mask) & m.mask;
        } while (b);

        // Random search for a multiplier that maps every subset without destructive collisions.
        for (int i = 0; i < size;) {
            do {
                m.magic = rng.sparse();
            } while (popcount((m.mask * m.magic) >> 56) < 6);
            ++attempt;
            for (i = 0; i < size; ++i) {
                unsigned idx = m.index(occupancy[i]);
                if (epoch[idx] < attempt) {
                    epoch[idx] = attempt;
                    m.table[idx] = reference[i];
                } else if (m.table[idx] != reference[i]) {
                    break;
                }
            }
        }
    }
}

void init_impl() {
    for (int s = 0; s < 64; ++s) {
        PAWN[WHITE][s] = step(s, -1, 1) | step(s, 1, 1);
        PAWN[BLACK][s] = step(s, -1, -1) | step(s, 1, -1);
        KNIGHT[s] = step(s, 1, 2) | step(s, 2, 1) | step(s, 2, -1) | step(s, 1, -2) |
                    step(s, -1, -2) | step(s, -2, -1) | step(s, -2, 1) | step(s, -1, 2);
        KING[s] = 0;
        for (int df = -1; df <= 1; ++df)
            for (int dr = -1; dr <= 1; ++dr)
                if (df || dr) KING[s] |= step(s, df, dr);
    }
    init_magics(rook_table, ROOK_MAGICS, rook_slow);
    init_magics(bishop_table, BISHOP_MAGICS, bishop_slow);

    for (int a = 0; a < 64; ++a)
        for (int b = 0; b < 64; ++b) {
            BETWEEN[a][b] = LINE[a][b] = 0;
            if (a == b) continue;
            for (Bitboard (*slow)(int, Bitboard) : {bishop_slow, rook_slow}) {
                if (slow(a, 0) & square_bb(b)) {
                    LINE[a][b] = (slow(a, 0) & slow(b, 0)) | square_bb(a) | square_bb(b);
                    BETWEEN[a][b] = slow(a, square_bb(b)) & slow(b, square_bb(a));
                }
            }
        }
}

}  // namespace

Bitboard bishop_slow(int s, Bitboard occ) { return ray_attacks(s, occ, BISHOP_DIRS); }
Bitboard rook_slow(int s, Bitboard occ) { return ray_attacks(s, occ, ROOK_DIRS); }

void init() {
    static std::once_flag flag;
    std::call_once(flag, init_impl);
}

Bitboard piece(PieceType pt, int s, Bitboard occ) {
    switch (pt) {
        case PieceType::KNIGHT: return knight(s);
        case PieceType::BISHOP: return bishop(s, occ);
        case PieceType::ROOK: return rook(s, occ);
        case PieceType::QUEEN: return queen(s, occ);
        case PieceType::KING: return king(s);
        default: return 0;
    }
}

}  // namespace attacks
}  // namespace coach
