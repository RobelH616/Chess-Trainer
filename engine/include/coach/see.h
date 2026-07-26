#pragma once
// Static exchange evaluation: the material outcome of a capture sequence on one
// square if both sides always recapture with their least valuable attacker and
// may stop whenever continuing would lose. Positive = good for the mover.
#include "coach/position.h"

namespace coach {

int see(const Position& pos, Move m);
// Material the side to move would lose if the opponent captured on `sq` first
// (0 if the square is empty or the exchange is not favourable for the attacker).
int see_square_threat(const Position& pos, int sq);

}  // namespace coach
