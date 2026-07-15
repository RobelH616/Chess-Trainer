#include "coach/search.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "coach/eval.h"
#include "coach/see.h"

namespace coach {

// ---------------------------------------------------------------- TT

void TranspositionTable::resize(size_t mb) {
    size_t entries = std::max<size_t>(1, mb) * 1024 * 1024 / sizeof(TTEntry);
    size_t pow2 = 1;
    while (pow2 * 2 <= entries) pow2 *= 2;
    table_.assign(pow2, TTEntry{});
    mask_ = pow2 - 1;
}

void TranspositionTable::clear() { std::fill(table_.begin(), table_.end(), TTEntry{}); }

const TTEntry* TranspositionTable::probe(Key key) const {
    const TTEntry& e = table_[key & mask_];
    return e.key == key && (e.bound_gen & 3) != BOUND_NONE ? &e : nullptr;
}

void TranspositionTable::store(Key key, Move m, int score, int depth, Bound b) {
    TTEntry& e = table_[key & mask_];
    const bool same = e.key == key;
    const bool stale = (e.bound_gen >> 2) != gen_;
    // Replace when the slot is from an older search, holds another position, or
    // the new result is at least nearly as deep / exact.
    if (!same || stale || b == BOUND_EXACT || depth + 2 >= e.depth) {
        if (m.is_null() && same) m = e.move;  // keep a known best move
        e.key = key;
        e.move = m;
        e.score = int16_t(score);
        e.depth = int8_t(std::clamp(depth, -1, 127));
        e.bound_gen = uint8_t(b | (gen_ << 2));
    }
}

int TranspositionTable::hashfull() const {
    int used = 0;
    const size_t n = std::min<size_t>(1000, table_.size());
    for (size_t i = 0; i < n; ++i)
        if ((table_[i].bound_gen & 3) != BOUND_NONE && (table_[i].bound_gen >> 2) == gen_) ++used;
    return int(used * 1000 / n);
}

// ---------------------------------------------------------------- helpers

namespace {

// Mate scores are stored relative to the node, not the root.
int to_tt(int s, int ply) { return s >= MATE_IN_MAX ? s + ply : s <= -MATE_IN_MAX ? s - ply : s; }
int from_tt(int s, int ply) { return s >= MATE_IN_MAX ? s - ply : s <= -MATE_IN_MAX ? s + ply : s; }

struct LmrTable {
    int r[64][64];
    LmrTable() {
        for (int d = 0; d < 64; ++d)
            for (int m = 0; m < 64; ++m)
                r[d][m] = (d && m) ? int(0.75 + std::log(d) * std::log(m) / 2.25) : 0;
    }
};
const LmrTable LMR;

bool has_non_pawn_material(const Position& pos, Color c) {
    return pos.pieces(c, KNIGHT) | pos.pieces(c, BISHOP) | pos.pieces(c, ROOK) | pos.pieces(c, QUEEN);
}

int victim_value(const Position& pos, Move m) {
    if (m.is_ep()) return PIECE_VALUE[PAWN];
    Piece v = pos.piece_on(m.to());
    return v == NO_PIECE ? 0 : PIECE_VALUE[type_of(v)];
}

// Pick the highest-scored remaining move (lazy selection sort: most nodes cut early).
Move pick(MoveList& list, int* scores, int i) {
    int best = i;
    for (int j = i + 1; j < list.size; ++j)
        if (scores[j] > scores[best]) best = j;
    std::swap(list.moves[i], list.moves[best]);
    std::swap(scores[i], scores[best]);
    return list.moves[i];
}

void history_update(int& h, int bonus) { h += bonus - h * std::abs(bonus) / 16384; }

}  // namespace

// ---------------------------------------------------------------- search

void Search::new_game() {
    tt_.clear();
    std::memset(killers_, 0, sizeof(killers_));
    std::memset(history_, 0, sizeof(history_));
}

bool Search::time_up() {
    if (limits_.nodes && nodes_ >= limits_.nodes) return true;
    if (hard_ms_ <= 0) return false;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
    return ms >= hard_ms_;
}

void Search::update_pv(int ply, Move m) {
    pv_[ply][ply] = m;
    for (int i = ply + 1; i < pv_len_[ply + 1]; ++i) pv_[ply][i] = pv_[ply + 1][i];
    pv_len_[ply] = std::max(pv_len_[ply + 1], ply + 1);
}

void Search::score_moves(const MoveList& list, int* scores, Move tt_move, int ply) const {
    for (int i = 0; i < list.size; ++i) {
        const Move m = list[i];
        const Piece p = pos_.piece_on(m.from());
        if (m == tt_move) {
            scores[i] = 10'000'000;
        } else if (m.is_promotion() && m.promotion_type() != QUEEN) {
            scores[i] = -300'000;  // underpromotions are almost never best
        } else if (m.is_capture() || m.is_promotion()) {
            int v = victim_value(pos_, m) + (m.is_promotion() ? PIECE_VALUE[QUEEN] : 0);
            int mvv_lva = v * 10 - PIECE_VALUE[type_of(p)] / 10;
            // Captures of a cheaper piece by a dearer one get checked with SEE.
            bool bad = PIECE_VALUE[type_of(p)] > v && see(pos_, m) < 0;
            scores[i] = (bad ? -200'000 : 1'000'000) + mvv_lva;
        } else if (ply < MAX_PLY && m == killers_[ply][0]) {
            scores[i] = 900'000;
        } else if (ply < MAX_PLY && m == killers_[ply][1]) {
            scores[i] = 800'000;
        } else {
            scores[i] = history_[p][m.to()];
        }
    }
}

int Search::qsearch(int alpha, int beta, int ply) {
    pv_len_[ply] = ply;
    if ((nodes_ & 2047) == 0 && time_up()) stop_ = true;
    if (stop_) return 0;
    ++nodes_;
    seldepth_ = std::max(seldepth_, ply);
    if (ply >= MAX_PLY - 1) return evaluate(pos_);
    if (pos_.insufficient_material()) return 0;

    const bool pv_node = beta - alpha > 1;
    const bool in_check = pos_.in_check();
    Move tt_move;
    if (const TTEntry* e = tt_.probe(pos_.hash())) {
        tt_move = e->move;
        int s = from_tt(e->score, ply);
        Bound b = Bound(e->bound_gen & 3);
        if (!pv_node && (b == BOUND_EXACT || (b == BOUND_LOWER && s >= beta) || (b == BOUND_UPPER && s <= alpha)))
            return s;
    }

    int best = -INF, stand = -INF;
    if (!in_check) {
        stand = evaluate(pos_);
        if (stand >= beta) return stand;
        alpha = std::max(alpha, stand);
        best = stand;
    }

    MoveList list;
    generate_pseudo(pos_, list, in_check ? GEN_ALL : GEN_NOISY);
    int scores[256];
    score_moves(list, scores, tt_move, MAX_PLY);
    int legal = 0;

    for (int i = 0; i < list.size; ++i) {
        const Move m = pick(list, scores, i);
        if (!in_check) {
            if (m.is_promotion() && m.promotion_type() != QUEEN) continue;
            if (m.is_capture() && !m.is_promotion()) {
                if (stand + victim_value(pos_, m) + 200 <= alpha) continue;  // delta pruning
                if (see(pos_, m) < 0) continue;
            }
        }
        const Color us = pos_.side_to_move();
        pos_.make_move(m);
        if (pos_.is_attacked(pos_.king_square(us), ~us)) {
            pos_.unmake_move();
            continue;
        }
        ++legal;
        int score = -qsearch(-beta, -alpha, ply + 1);
        pos_.unmake_move();
        if (stop_) return 0;
        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                update_pv(ply, m);
                if (score >= beta) break;
            }
        }
    }
    if (in_check && legal == 0) return -MATE + ply;
    return best;
}

int Search::negamax(int depth, int alpha, int beta, int ply, bool allow_null) {
    pv_len_[ply] = ply;
    if ((nodes_ & 2047) == 0 && time_up()) stop_ = true;
    if (stop_) return 0;
    seldepth_ = std::max(seldepth_, ply);

    if (pos_.is_fifty_move_draw() || pos_.is_repetition() || pos_.insufficient_material()) return 0;
    if (ply >= MAX_PLY - 1) return evaluate(pos_);

    // Mate distance pruning: no line from here can beat a mate already found nearer the root.
    alpha = std::max(alpha, -MATE + ply);
    beta = std::min(beta, MATE - ply - 1);
    if (alpha >= beta) return alpha;

    const bool in_check = pos_.in_check();
    if (in_check) ++depth;  // check extension
    if (depth <= 0) return qsearch(alpha, beta, ply);
    ++nodes_;

    const bool pv_node = beta - alpha > 1;
    Move tt_move;
    if (const TTEntry* e = tt_.probe(pos_.hash())) {
        tt_move = e->move;
        if (!pv_node && e->depth >= depth) {
            int s = from_tt(e->score, ply);
            Bound b = Bound(e->bound_gen & 3);
            if (b == BOUND_EXACT || (b == BOUND_LOWER && s >= beta) || (b == BOUND_UPPER && s <= alpha)) return s;
        }
    }

    const int static_eval = in_check ? -INF : evaluate(pos_);
    const Color us = pos_.side_to_move();

    if (!pv_node && !in_check) {
        // Reverse futility: far above beta at low depth, assume it holds.
        if (depth <= 6 && static_eval - 90 * depth >= beta && !is_mate_score(beta)) return static_eval;
        // Null move: if passing still beats beta, a real move will too (not in zugzwang-prone endings).
        if (allow_null && depth >= 3 && static_eval >= beta && has_non_pawn_material(pos_, us)) {
            int r = 3 + depth / 6;
            pos_.make_null();
            int s = -negamax(depth - 1 - r, -beta, -beta + 1, ply + 1, false);
            pos_.unmake_null();
            if (stop_) return 0;
            if (s >= beta) return is_mate_score(s) ? beta : s;
        }
    }

    MoveList list;
    generate_pseudo(pos_, list, GEN_ALL);
    int scores[256];
    score_moves(list, scores, tt_move, ply);

    const int orig_alpha = alpha;
    int best = -INF, legal = 0;
    Move best_move;
    Move quiets_tried[64];
    int n_quiets = 0;

    for (int i = 0; i < list.size; ++i) {
        const Move m = pick(list, scores, i);
        const bool quiet = !m.is_capture() && !m.is_promotion();
        const Piece moved = pos_.piece_on(m.from());

        // Late move pruning: at shallow depth, quiet moves this far down the list rarely matter.
        if (!pv_node && !in_check && quiet && best > -MATE_IN_MAX && depth <= 4 && legal >= 4 + 2 * depth * depth)
            continue;

        pos_.make_move(m);
        if (pos_.is_attacked(pos_.king_square(us), ~us)) {
            pos_.unmake_move();
            continue;
        }
        ++legal;
        const bool gives_check = pos_.in_check();

        // Futility pruning: a quiet move cannot lift a hopeless static eval above alpha.
        if (!pv_node && !in_check && quiet && !gives_check && legal > 1 && depth <= 3 &&
            static_eval + 100 + 120 * depth <= alpha) {
            pos_.unmake_move();
            continue;
        }

        const int new_depth = depth - 1;
        int score;
        if (legal == 1) {
            score = -negamax(new_depth, -beta, -alpha, ply + 1, true);
        } else {
            int r = 0;
            if (depth >= 3 && legal > 3 && quiet && !in_check && !gives_check) {
                r = LMR.r[std::min(depth, 63)][std::min(legal, 63)];
                if (pv_node) --r;
                if (m == killers_[ply][0] || m == killers_[ply][1]) --r;
                r = std::clamp(r, 0, new_depth - 1);
            }
            score = -negamax(new_depth - r, -alpha - 1, -alpha, ply + 1, true);
            if (score > alpha && r > 0) score = -negamax(new_depth, -alpha - 1, -alpha, ply + 1, true);
            if (score > alpha && score < beta) score = -negamax(new_depth, -beta, -alpha, ply + 1, true);
        }
        pos_.unmake_move();
        if (stop_) return 0;

        if (score > best) {
            best = score;
            best_move = m;
            if (score > alpha) {
                alpha = score;
                update_pv(ply, m);
                if (score >= beta) {
                    if (quiet) {
                        if (killers_[ply][0] != m) {
                            killers_[ply][1] = killers_[ply][0];
                            killers_[ply][0] = m;
                        }
                        int bonus = std::min(depth * depth, 400);
                        history_update(history_[moved][m.to()], bonus);
                        for (int q = 0; q < n_quiets; ++q) {
                            Move qm = quiets_tried[q];
                            history_update(history_[pos_.piece_on(qm.from())][qm.to()], -bonus);
                        }
                    }
                    break;
                }
            }
        }
        if (quiet && n_quiets < 64) quiets_tried[n_quiets++] = m;
    }

    if (legal == 0) return in_check ? -MATE + ply : 0;

    Bound b = best >= beta ? BOUND_LOWER : best > orig_alpha ? BOUND_EXACT : BOUND_UPPER;
    tt_.store(pos_.hash(), best_move, to_tt(best, ply), depth, b);
    return best;
}

int Search::search_root(int depth, int alpha, int beta, const std::vector<Move>& excluded, PvLine& out) {
    pv_len_[0] = 0;
    int best = -INF;
    bool first = true;
    for (Move m : root_moves_) {
        if (std::find(excluded.begin(), excluded.end(), m) != excluded.end()) continue;
        pos_.make_move(m);
        ++nodes_;
        int score;
        if (first) {
            score = -negamax(depth - 1, -beta, -alpha, 1, true);
        } else {
            score = -negamax(depth - 1, -alpha - 1, -alpha, 1, true);
            if (score > alpha && score < beta) score = -negamax(depth - 1, -beta, -alpha, 1, true);
        }
        pos_.unmake_move();
        if (stop_) break;
        first = false;
        if (score > best) {
            best = score;
            out.pv.assign(1, m);
            for (int i = 1; i < pv_len_[1]; ++i) out.pv.push_back(pv_[1][i]);
            alpha = std::max(alpha, score);
        }
    }
    out.score = best;
    out.depth = depth;
    if (!out.pv.empty() && excluded.empty()) tt_.store(pos_.hash(), out.pv[0], to_tt(best, 0), depth, BOUND_EXACT);
    return best;
}

SearchResult Search::go(const Position& root, const SearchLimits& limits,
                        const std::function<void(const SearchInfo&)>& on_info) {
    pos_ = root;
    limits_ = limits;
    stop_ = false;
    nodes_ = 0;
    start_ = std::chrono::steady_clock::now();
    tt_.new_search();
    for (auto& row : history_)
        for (auto& h : row) h /= 2;

    // Time budget: soft limit decides whether to start another iteration,
    // hard limit aborts mid-search.
    const Color us = root.side_to_move();
    soft_ms_ = hard_ms_ = 0;
    if (limits.movetime_ms > 0) {
        soft_ms_ = hard_ms_ = std::max<int64_t>(1, limits.movetime_ms - 10);
    } else if (limits.time_ms[us] > 0 && !limits.infinite) {
        int64_t t = limits.time_ms[us], inc = limits.inc_ms[us];
        int mtg = limits.movestogo > 0 ? std::min(limits.movestogo, 40) : 30;
        int64_t base = t / mtg + inc * 3 / 4;
        soft_ms_ = std::max<int64_t>(1, std::min(base, t / 2));
        hard_ms_ = std::max<int64_t>(1, std::min(base * 4, t / 2) - 20);
    }

    SearchResult result;
    MoveList legal;
    generate_legal(pos_, legal);
    root_moves_.assign(legal.begin(), legal.end());
    if (root_moves_.empty()) return result;

    const bool steering = steer_fn && steer_margin_cp > 0;
    int multipv = std::max(1, limits.multipv);
    if (steering) multipv = std::max(multipv, steer_candidates);
    multipv = std::min<int>(multipv, int(root_moves_.size()));

    std::vector<PvLine> lines;
    for (int depth = 1; depth <= limits.depth; ++depth) {
        seldepth_ = 0;
        std::vector<PvLine> cur;
        std::vector<Move> excluded;
        for (int i = 0; i < multipv; ++i) {
            PvLine line;
            search_root(depth, -INF, INF, excluded, line);
            if (stop_ || line.pv.empty()) break;
            excluded.push_back(line.pv[0]);
            cur.push_back(std::move(line));
        }
        // An interrupted iteration is only trusted if nothing better exists.
        if (stop_ && !lines.empty()) break;
        if (cur.empty()) break;
        std::stable_sort(cur.begin(), cur.end(), [](const PvLine& a, const PvLine& b) { return a.score > b.score; });
        lines = cur;
        result.depth = depth;

        // Next iteration searches this iteration's PV moves first, in rank order.
        std::vector<Move> order;
        for (const auto& l : lines) order.push_back(l.pv[0]);
        for (Move m : root_moves_)
            if (std::find(order.begin(), order.end(), m) == order.end()) order.push_back(m);
        root_moves_ = order;

        if (on_info) {
            SearchInfo info;
            info.depth = depth;
            info.seldepth = seldepth_;
            info.nodes = nodes_;
            info.time_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
            info.hashfull = tt_.hashfull();
            info.lines = lines;
            on_info(info);
        }
        if (stop_) break;
        if (limits.nodes && nodes_ >= limits.nodes) break;
        if (soft_ms_ > 0) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_).count();
            if (ms * 2 > soft_ms_) break;  // the next iteration would likely overrun
        }
        if (root_moves_.size() == 1 && (soft_ms_ > 0) && depth >= 4) break;  // forced move
        if (is_mate_score(lines[0].score) && depth >= 2 * std::abs(mate_in(lines[0].score)) + 4 && !limits.infinite)
            break;
    }

    result.lines = lines;
    result.nodes = nodes_;
    result.best = lines[0].pv[0];
    if (lines[0].pv.size() > 1) result.ponder = lines[0].pv[1];

    if (steering && !is_mate_score(lines[0].score)) {
        double best_sim = -1e18;
        size_t pick_idx = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].score < lines[0].score - steer_margin_cp) continue;
            Position end = root;
            for (Move m : lines[i].pv) end.make_move(m);
            double sim = steer_fn(end, lines[i]);
            if (sim > best_sim) best_sim = sim, pick_idx = i;
        }
        if (pick_idx != 0) {
            result.best = lines[pick_idx].pv[0];
            result.ponder = lines[pick_idx].pv.size() > 1 ? lines[pick_idx].pv[1] : Move::none();
            result.steered = true;
        }
    }
    return result;
}

}  // namespace coach
