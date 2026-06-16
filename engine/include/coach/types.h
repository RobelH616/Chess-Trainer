#pragma once
// Core value types shared by the whole engine: squares, pieces, moves.
#include <cstdint>
#include <string>

namespace coach {

using Bitboard = uint64_t;
using Key = uint64_t;

enum Color : int { WHITE = 0, BLACK = 1 };
constexpr Color operator~(Color c) { return Color(c ^ 1); }

enum PieceType : int { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING, NO_PIECE_TYPE };

// 0..5 white P N B R Q K, 6..11 black, 12 = empty.
enum Piece : int {
    W_PAWN, W_KNIGHT, W_BISHOP, W_ROOK, W_QUEEN, W_KING,
    B_PAWN, B_KNIGHT, B_BISHOP, B_ROOK, B_QUEEN, B_KING,
    NO_PIECE
};
constexpr Piece make_piece(Color c, PieceType pt) { return Piece(c * 6 + pt); }
constexpr PieceType type_of(Piece p) { return PieceType(p % 6); }
constexpr Color color_of(Piece p) { return Color(p / 6); }

// a1 = 0, b1 = 1, ..., h8 = 63.
enum Square : int {
    A1, B1, C1, D1, E1, F1, G1, H1,
    A2, B2, C2, D2, E2, F2, G2, H2,
    A3, B3, C3, D3, E3, F3, G3, H3,
    A4, B4, C4, D4, E4, F4, G4, H4,
    A5, B5, C5, D5, E5, F5, G5, H5,
    A6, B6, C6, D6, E6, F6, G6, H6,
    A7, B7, C7, D7, E7, F7, G7, H7,
    A8, B8, C8, D8, E8, F8, G8, H8,
    NO_SQUARE
};
constexpr int file_of(int s) { return s & 7; }
constexpr int rank_of(int s) { return s >> 3; }
constexpr int make_square(int file, int rank) { return rank * 8 + file; }
// Square as seen from `c`'s side (rank flipped for black).
constexpr int relative_square(Color c, int s) { return c == WHITE ? s : s ^ 56; }

enum CastlingRight : int { WHITE_OO = 1, WHITE_OOO = 2, BLACK_OO = 4, BLACK_OOO = 8, ALL_CASTLING = 15 };

// 16-bit move: bits 0-5 from, 6-11 to, 12-15 flags (Chess Programming Wiki layout).
enum MoveFlag : int {
    QUIET = 0, DOUBLE_PUSH = 1, KING_CASTLE = 2, QUEEN_CASTLE = 3,
    CAPTURE = 4, EP_CAPTURE = 5,
    PROMO_N = 8, PROMO_B = 9, PROMO_R = 10, PROMO_Q = 11,
    PROMO_CAPTURE_N = 12, PROMO_CAPTURE_B = 13, PROMO_CAPTURE_R = 14, PROMO_CAPTURE_Q = 15
};

struct Move {
    uint16_t data = 0;

    constexpr Move() = default;
    constexpr explicit Move(uint16_t d) : data(d) {}
    constexpr Move(int from, int to, int flags)
        : data(uint16_t(from | (to << 6) | (flags << 12))) {}

    constexpr int from() const { return data & 63; }
    constexpr int to() const { return (data >> 6) & 63; }
    constexpr int flags() const { return data >> 12; }
    constexpr bool is_capture() const { return flags() & 4; }
    constexpr bool is_promotion() const { return flags() & 8; }
    constexpr bool is_castle() const { return flags() == KING_CASTLE || flags() == QUEEN_CASTLE; }
    constexpr bool is_ep() const { return flags() == EP_CAPTURE; }
    constexpr PieceType promotion_type() const { return PieceType(KNIGHT + (flags() & 3)); }
    constexpr bool is_null() const { return data == 0; }

    constexpr bool operator==(const Move&) const = default;

    static constexpr Move none() { return Move(); }
};

std::string square_name(int s);
int parse_square(const std::string& s);  // returns NO_SQUARE on failure
std::string move_to_uci(Move m);

}  // namespace coach
