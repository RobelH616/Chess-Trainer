#pragma once
// Search: iterative-deepening negamax with alpha-beta (PVS), quiescence
// search, a transposition table, null-move pruning, late-move reductions and
// MultiPV. Optional root "steering" picks, among moves within a margin of the
// best, the one whose principal line scores highest under a caller-supplied
// similarity function: the hook the coach uses to aim games at weaknesses.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

#include "coach/movegen.h"
#include "coach/position.h"

namespace coach {

constexpr int MAX_PLY = 128;
constexpr int INF = 32001;
constexpr int MATE = 32000;
constexpr int MATE_IN_MAX = MATE - MAX_PLY;

inline bool is_mate_score(int s) { return s >= MATE_IN_MAX || s <= -MATE_IN_MAX; }
// Moves (not plies) to mate; positive if the side to move mates.
inline int mate_in(int s) { return s > 0 ? (MATE - s + 1) / 2 : -(MATE + s) / 2; }

enum Bound : uint8_t { BOUND_NONE, BOUND_UPPER, BOUND_LOWER, BOUND_EXACT };

struct TTEntry {
    Key key;
    Move move;
    int16_t score;
    int8_t depth;
    uint8_t bound_gen;  // low 2 bits bound, high 6 bits generation
};

class TranspositionTable {
public:
    explicit TranspositionTable(size_t mb = 16) { resize(mb); }
    void resize(size_t mb);
    void clear();
    void new_search() { gen_ = (gen_ + 1) & 63; }
    const TTEntry* probe(Key key) const;
    void store(Key key, Move m, int score, int depth, Bound b);
    int hashfull() const;  // permille of a sample in use this generation

private:
    std::vector<TTEntry> table_;
    uint64_t mask_ = 0;
    uint8_t gen_ = 0;
};

struct SearchLimits {
    int depth = MAX_PLY - 1;
    int64_t movetime_ms = 0;
    int64_t time_ms[2] = {0, 0};
    int64_t inc_ms[2] = {0, 0};
    int movestogo = 0;
    uint64_t nodes = 0;
    bool infinite = false;
    int multipv = 1;
};

struct PvLine {
    int score = 0;  // side-to-move relative, centipawns or mate score
    int depth = 0;
    std::vector<Move> pv;
};

struct SearchInfo {
    int depth = 0;
    int seldepth = 0;
    uint64_t nodes = 0;
    int64_t time_ms = 0;
    int hashfull = 0;
    std::vector<PvLine> lines;  // best first
};

struct SearchResult {
    Move best;
    Move ponder;
    std::vector<PvLine> lines;
    int depth = 0;
    uint64_t nodes = 0;
    bool steered = false;  // best was chosen by the steering hook, not raw score
};

// Similarity of the position reached at the end of a candidate's PV to the
// player's weaknesses; higher = more desirable. Called with the root position
// after the PV has been played out on a copy.
using SteerFn = std::function<double(const Position& pv_end, const PvLine& line)>;

class Search {
public:
    explicit Search(size_t hash_mb = 16) : tt_(hash_mb) {}

    SearchResult go(const Position& root, const SearchLimits& limits,
                    const std::function<void(const SearchInfo&)>& on_info = {});
    void stop() { stop_.store(true, std::memory_order_relaxed); }
    void set_hash(size_t mb) { tt_.resize(mb); }
    void new_game();  // clears TT and heuristics

    // Steering: when set and steer_margin_cp > 0, the root uses MultiPV to find
    // all moves within the margin of the best and plays the one steer_fn likes most.
    SteerFn steer_fn;
    int steer_margin_cp = 0;
    int steer_candidates = 5;

    uint64_t nodes() const { return nodes_; }

private:
    int negamax(int depth, int alpha, int beta, int ply, bool allow_null);
    int qsearch(int alpha, int beta, int ply);
    int search_root(int depth, int alpha, int beta, const std::vector<Move>& excluded, PvLine& out);
    void score_moves(const MoveList& list, int* scores, Move tt_move, int ply) const;
    bool time_up();
    void update_pv(int ply, Move m);

    Position pos_;
    TranspositionTable tt_;
    std::atomic<bool> stop_{false};
    SearchLimits limits_;
    std::chrono::steady_clock::time_point start_;
    int64_t soft_ms_ = 0, hard_ms_ = 0;
    uint64_t nodes_ = 0;
    int seldepth_ = 0;
    std::vector<Move> root_moves_;

    Move killers_[MAX_PLY][2] = {};
    int history_[12][64] = {};
    Move pv_[MAX_PLY][MAX_PLY] = {};
    int pv_len_[MAX_PLY] = {};
};

}  // namespace coach
