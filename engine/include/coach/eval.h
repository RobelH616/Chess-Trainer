#pragma once
// Static evaluation: PeSTO material + piece-square tables tapered between
// middlegame and endgame by game phase, plus mobility, pawn structure, king
// safety and the bishop pair.
#include "coach/position.h"

namespace coach {

constexpr int PIECE_VALUE[6] = {100, 320, 330, 500, 900, 20000};  // for SEE / ordering

// Per-term breakdown, in centipawns from White's point of view, already
// tapered. Used for coaching explanations ("your king safety dropped by 80").
struct EvalTerms {
    int material_psqt = 0;
    int mobility = 0;
    int pawn_structure = 0;
    int king_safety = 0;
    int bishop_pair = 0;
    int tempo = 0;
    int phase = 0;  // 24 = full middlegame, 0 = bare endgame
    int total() const { return material_psqt + mobility + pawn_structure + king_safety + bishop_pair + tempo; }
};

EvalTerms evaluate_terms(const Position& pos);
int evaluate(const Position& pos);  // side-to-move relative
int game_phase(const Position& pos);

}  // namespace coach
