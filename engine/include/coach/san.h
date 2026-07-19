#pragma once
// Standard Algebraic Notation, and game-termination status.
#include <string>

#include "coach/position.h"
#include "coach/types.h"

namespace coach {

std::string to_san(Position& pos, Move m);                 // m must be legal in pos
Move parse_san(Position& pos, const std::string& san);     // none() if not a legal move

enum class GameStatus { Ongoing, Checkmate, Stalemate, FiftyMove, Threefold, Insufficient };
GameStatus game_status(Position& pos);
const char* status_name(GameStatus s);

}  // namespace coach
