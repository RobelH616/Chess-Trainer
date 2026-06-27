#pragma once
// Move generation. Moves are generated pseudo-legally (they may leave the
// king in check) and then filtered by making each one and testing whether the
// mover's king is attacked. That is simpler to get right than pin-aware
// generation, and perft proves it correct.
#include <array>
#include <string>

#include "coach/position.h"

namespace coach {

struct MoveList {
    std::array<Move, 256> moves;  // max legal moves in any position is 218
    int size = 0;

    void push(Move m) { moves[size++] = m; }
    Move* begin() { return moves.data(); }
    Move* end() { return moves.data() + size; }
    const Move* begin() const { return moves.data(); }
    const Move* end() const { return moves.data() + size; }
    Move operator[](int i) const { return moves[i]; }
    bool contains(Move m) const;
};

enum GenType { GEN_ALL, GEN_NOISY, GEN_QUIET };
// GEN_NOISY = captures (incl. en passant and promotion-captures) + quiet promotions.
// GEN_QUIET = everything else. GEN_NOISY ∪ GEN_QUIET = GEN_ALL.

void generate_pseudo(const Position& pos, MoveList& list, GenType type = GEN_ALL);
void generate_legal(Position& pos, MoveList& list, GenType type = GEN_ALL);
bool is_legal(Position& pos, Move m);  // m must be pseudo-legal
bool is_pseudo_legal(const Position& pos, Move m);  // validates e.g. a TT move

// Parse a UCI move string ("e2e4", "e7e8q") against the legal moves; none() if illegal.
Move parse_uci_move(Position& pos, const std::string& s);

}  // namespace coach
