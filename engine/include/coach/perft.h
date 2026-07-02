#pragma once
// Perft: count leaf nodes of the legal move tree. Comparing against published
// counts is the standard way to prove move generation is correct.
#include <cstdint>
#include <utility>
#include <vector>

#include "coach/position.h"

namespace coach {

uint64_t perft(Position& pos, int depth);
// Per-root-move counts, for bisecting a mismatch against another engine.
std::vector<std::pair<Move, uint64_t>> perft_divide(Position& pos, int depth);

struct PerftCase {
    const char* name;
    const char* fen;
    std::vector<uint64_t> counts;  // counts[d-1] = perft(d)
};
// Standard positions from the Chess Programming Wiki "Perft Results" page.
const std::vector<PerftCase>& perft_suite();

}  // namespace coach
