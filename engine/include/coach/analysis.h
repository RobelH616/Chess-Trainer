#pragma once
// Post-game analysis: judge every move by the win probability it gave away,
// explain mistakes with motif tags, and record tactical opportunities (taken
// or missed) so the coach can report rates, not just counts.
#include <string>
#include <vector>

#include "coach/motifs.h"
#include "coach/position.h"
#include "coach/search.h"

namespace coach {

// 1 / (1 + 10^(-cp/400)): expected score for the side the cp is relative to.
double win_probability(int cp);
// Mate scores become large-but-finite centipawns so win probability saturates.
int score_to_cp(int score);

struct AnalysisConfig {
    int depth = 10;
    int64_t movetime_ms = 0;  // per position, if > 0 (overrides depth as the limit)
    uint64_t nodes = 0;       // per position, if > 0
    double inaccuracy = 0.10;  // win-probability loss thresholds
    double mistake = 0.20;
    double blunder = 0.30;
    int opportunity_gap_cp = 80;  // best must beat the 2nd-best move by this much to count
    int max_mate = 5;             // mates up to this length count as "missed mate"
};

struct Opportunity {
    std::string motif;  // fork | pin | skewer | discovered_attack | win_material | mate
    bool taken = false;
    std::vector<int> squares;
};

struct MoveAnalysis {
    int ply = 0;
    std::string fen_before;
    Color mover = WHITE;
    Move played, best;
    std::vector<Move> best_line;   // from fen_before
    std::vector<Move> refutation;  // opponent's best line after the played move
    int cp_before = 0, cp_after = 0;  // mover's point of view
    double wp_before = 0.5, wp_after = 0.5;
    std::string cls = "ok";  // ok | inaccuracy | mistake | blunder
    std::string phase;       // opening | middlegame | endgame
    std::vector<Motif> motifs;  // why the move was bad (only for non-ok moves)
    std::vector<Opportunity> opportunities;
};

std::string classify(double wp_loss, const AnalysisConfig& cfg);
std::string phase_name(const Position& pos);

class GameAnalyzer {
public:
    explicit GameAnalyzer(size_t hash_mb = 32) : search_(hash_mb) {}
    // Moves are UCI strings; throws std::invalid_argument on an illegal move.
    std::vector<MoveAnalysis> analyse(const std::string& start_fen, const std::vector<std::string>& moves,
                                      const AnalysisConfig& cfg = {});
    // Motifs for a single move (no search-dependent tags such as mates).
    std::vector<Motif> detect_motifs(const std::string& fen, const std::string& uci);
    void stop() { search_.stop(); }

private:
    struct Eval {
        int score = 0;  // side to move
        std::vector<Move> pv;
        int second = -INF;  // second-best score (MultiPV 2), -INF if only one move
        bool terminal = false;
    };
    Eval evaluate_position(const Position& pos, const AnalysisConfig& cfg);
    Search search_;
};

}  // namespace coach
