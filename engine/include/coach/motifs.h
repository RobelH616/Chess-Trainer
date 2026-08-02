#pragma once
// Tactical motif detectors. Each returns a tag plus the squares involved so
// the UI can draw them. They are pattern predicates on a single position or
// move; deciding whether a pattern *mattered* is the analyser's job (it
// combines these with search scores).
#include <optional>
#include <string>
#include <vector>

#include "coach/position.h"

namespace coach {

struct Motif {
    std::string tag;
    std::vector<int> squares;
};

// Every tag the analyser can emit, in a fixed order (bit index in feature masks).
const std::vector<std::string>& motif_tags();
int motif_bit(const std::string& tag);  // -1 if unknown

// `pos` is the position *before* `m`; pos is restored on return.

// The moved piece attacks two or more enemy pieces that are the king, worth
// more than it, or undefended, and it cannot simply be taken.
std::optional<Motif> fork_after(Position& pos, Move m);

// A capture that wins material by static exchange (>= threshold centipawns).
std::optional<Motif> wins_material(Position& pos, Move m, int threshold = 100);

// Moving the piece opens a line for a friendly slider onto a valuable or undefended enemy piece.
std::optional<Motif> discovered_attack(Position& pos, Move m);

// A pin or skewer by the mover that did not exist before the move.
std::optional<Motif> new_pin_or_skewer(Position& pos, Move m);

// All pins/skewers by `by` in the position: {pin|skewer, [slider, front, back]}.
std::vector<Motif> pins_and_skewers(const Position& pos, Color by);

// `c`'s pieces the opponent can win by exchange, worst first: {hanging_piece, [sq]}.
std::vector<Motif> hanging_pieces(const Position& pos, Color c, int threshold = 100);

// King on its back rank with no flight squares off it, and the opponent has a rook or queen.
std::optional<Motif> back_rank_weakness(const Position& pos, Color c);

}  // namespace coach
