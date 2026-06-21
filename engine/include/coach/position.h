#pragma once
// Board state: 12 piece bitboards plus occupancy, a mailbox for O(1) "what is
// on this square", incremental Zobrist hashing and an undo stack.
#include <string>
#include <vector>

#include "coach/bitboard.h"
#include "coach/types.h"

namespace coach {

inline const std::string START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

namespace zobrist {
extern Key PIECE_SQUARE[12][64];
extern Key SIDE;
extern Key CASTLING[16];
extern Key EP_FILE[8];
void init();
}  // namespace zobrist

// Everything make_move overwrites that cannot be recomputed from the move.
struct Undo {
    Move move;
    Piece captured;
    int castling;
    int ep;
    int halfmove;
    Key hash;
};

class Position {
public:
    Position();  // start position
    explicit Position(const std::string& fen);

    bool set_fen(const std::string& fen);  // false on malformed input (position unchanged)
    std::string fen() const;

    // Piece placement
    Bitboard pieces(Piece p) const { return pieces_[p]; }
    Bitboard pieces(Color c, PieceType pt) const { return pieces_[make_piece(c, pt)]; }
    Bitboard pieces(PieceType pt) const { return pieces_[pt] | pieces_[pt + 6]; }
    Bitboard occupancy(Color c) const { return occ_[c]; }
    Bitboard occupancy() const { return occ_[WHITE] | occ_[BLACK]; }
    Piece piece_on(int s) const { return board_[s]; }
    int king_square(Color c) const { return lsb(pieces_[make_piece(c, KING)]); }

    // State
    Color side_to_move() const { return stm_; }
    int castling_rights() const { return castling_; }
    int ep_square() const { return ep_; }
    int halfmove_clock() const { return halfmove_; }
    int fullmove_number() const { return fullmove_; }
    Key hash() const { return hash_; }
    int ply_count() const { return int(history_.size()); }  // moves made since set_fen

    // Attacks
    Bitboard attackers_to(int s, Bitboard occ) const;  // both colours
    bool is_attacked(int s, Color by) const;
    bool in_check() const { return is_attacked(king_square(stm_), ~stm_); }
    Bitboard checkers() const;

    // Moves
    void make_move(Move m);
    void unmake_move();
    void make_null();
    void unmake_null();
    Move last_move() const { return history_.empty() ? Move::none() : history_.back().move; }

    // Draw detection: 50-move rule, repetition since the last irreversible move,
    // and insufficient material (K vs K, K+minor vs K).
    bool is_repetition() const;
    int repetition_count() const;  // occurrences of the current position, including now
    bool is_fifty_move_draw() const { return halfmove_ >= 100; }
    bool insufficient_material() const;

    Key compute_hash() const;  // from scratch; used by tests to check incremental updates
    std::string pretty() const;

private:
    void clear();
    void put_piece(Piece p, int s);
    void remove_piece(int s);
    void move_piece(int from, int to);

    Bitboard pieces_[12];
    Bitboard occ_[2];
    Piece board_[64];
    Color stm_;
    int castling_;
    int ep_;
    int halfmove_;
    int fullmove_;
    Key hash_;
    std::vector<Undo> history_;
};

}  // namespace coach
