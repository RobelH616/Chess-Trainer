#include "coach/analysis.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "coach/eval.h"
#include "coach/movegen.h"

namespace coach {

double win_probability(int cp) { return 1.0 / (1.0 + std::pow(10.0, -cp / 400.0)); }

int score_to_cp(int score) {
    if (score >= MATE_IN_MAX) return 10000 - (MATE - score);
    if (score <= -MATE_IN_MAX) return -10000 + (MATE + score);
    return std::clamp(score, -9000, 9000);
}

std::string classify(double loss, const AnalysisConfig& cfg) {
    if (loss > cfg.blunder) return "blunder";
    if (loss > cfg.mistake) return "mistake";
    if (loss > cfg.inaccuracy) return "inaccuracy";
    return "ok";
}

std::string phase_name(const Position& pos) {
    if (game_phase(pos) <= 8) return "endgame";
    if (pos.fullmove_number() <= 12) return "opening";
    return "middlegame";
}

GameAnalyzer::Eval GameAnalyzer::evaluate_position(const Position& pos, const AnalysisConfig& cfg) {
    Eval e;
    Position p = pos;
    MoveList legal;
    generate_legal(p, legal);
    if (legal.size == 0) {
        e.terminal = true;
        e.score = p.in_check() ? -MATE : 0;
        return e;
    }
    SearchLimits lim;
    lim.depth = cfg.depth;
    lim.movetime_ms = cfg.movetime_ms;
    lim.nodes = cfg.nodes;
    lim.multipv = 2;
    SearchResult r = search_.go(pos, lim);
    if (r.lines.empty()) return e;
    e.score = r.lines[0].score;
    e.pv = r.lines[0].pv;
    if (r.lines.size() > 1) e.second = r.lines[1].score;
    return e;
}

std::vector<MoveAnalysis> GameAnalyzer::analyse(const std::string& start_fen, const std::vector<std::string>& moves,
                                                const AnalysisConfig& cfg) {
    Position pos;
    if (!pos.set_fen(start_fen)) throw std::invalid_argument("invalid FEN: " + start_fen);
    std::vector<Position> positions{pos};
    std::vector<Move> played;
    for (const auto& u : moves) {
        Move m = parse_uci_move(pos, u);
        if (m.is_null()) throw std::invalid_argument("illegal move " + u + " in " + pos.fen());
        played.push_back(m);
        pos.make_move(m);
        positions.push_back(pos);
    }

    search_.new_game();
    std::vector<Eval> evals;
    for (const auto& p : positions) evals.push_back(evaluate_position(p, cfg));

    std::vector<MoveAnalysis> out;
    for (size_t i = 0; i < played.size(); ++i) {
        Position before = positions[i];
        const Eval& e = evals[i];
        const Eval& next = evals[i + 1];
        MoveAnalysis a;
        a.ply = int(i);
        a.fen_before = before.fen();
        a.mover = before.side_to_move();
        a.played = played[i];
        a.best = e.pv.empty() ? played[i] : e.pv[0];
        a.best_line = e.pv;
        a.refutation = next.pv;
        a.cp_before = score_to_cp(e.score);
        // A move cannot be better than the best move; differences are search noise.
        a.cp_after = a.played == a.best ? a.cp_before : std::min(a.cp_before, -score_to_cp(next.score));
        a.wp_before = win_probability(a.cp_before);
        a.wp_after = win_probability(a.cp_after);
        const double loss = a.wp_before - a.wp_after;
        a.cls = classify(loss, cfg);
        a.phase = phase_name(before);

        // ---- Opportunities: did the best move contain a tactic that mattered?
        if (!e.pv.empty()) {
            const Move b = a.best;
            const bool mate = e.score >= MATE_IN_MAX && mate_in(e.score) <= cfg.max_mate;
            const bool decisive = e.second > -INF && score_to_cp(e.score) - score_to_cp(e.second) >= cfg.opportunity_gap_cp;
            if (mate || decisive) {
                std::vector<Motif> found;
                if (mate) found.push_back({"mate", {b.from(), b.to()}});
                // A forced mate is the whole story; other patterns in the same move are noise.
                if (!mate) {
                if (auto f = fork_after(before, b)) found.push_back(*f);
                if (auto p = new_pin_or_skewer(before, b)) found.push_back(*p);
                if (auto d = discovered_attack(before, b)) found.push_back(*d);
                if (auto w = wins_material(before, b)) found.push_back(*w);
                }
                const bool taken = a.played == b || loss < 0.05;
                for (auto& m : found) a.opportunities.push_back({m.tag, taken, m.squares});
            }
        }

        // ---- Mistake explanations.
        if (a.cls != "ok") {
            for (const auto& o : a.opportunities)
                if (!o.taken) a.motifs.push_back({"missed_" + o.motif, o.squares});

            Position after = before;
            after.make_move(a.played);
            if (next.score >= MATE_IN_MAX) {
                a.motifs.push_back({"allowed_mate", next.pv.empty() ? std::vector<int>{} :
                                                    std::vector<int>{next.pv[0].from(), next.pv[0].to()}});
                if (auto br = back_rank_weakness(after, a.mover)) a.motifs.push_back(*br);
            }
            // Pieces left en prise by this move (not already hanging before it).
            auto hanging_before = hanging_pieces(before, a.mover);
            for (const auto& h : hanging_pieces(after, a.mover)) {
                int sq = h.squares[0];
                bool was = sq != a.played.to() && std::any_of(hanging_before.begin(), hanging_before.end(),
                                                              [&](const Motif& x) { return x.squares[0] == sq; });
                if (!was) {
                    a.motifs.push_back(h);
                    break;
                }
            }
            const bool mated = next.score >= MATE_IN_MAX;
            if (!next.pv.empty() && !mated) {
                Move reply = next.pv[0];
                if (auto f = fork_after(after, reply)) a.motifs.push_back({"allowed_fork", f->squares});
                if (auto p = new_pin_or_skewer(after, reply)) a.motifs.push_back({"allowed_pin", p->squares});
            }
            if (a.motifs.empty()) a.motifs.push_back({"positional", {a.played.from(), a.played.to()}});
        }
        out.push_back(std::move(a));
    }
    return out;
}

std::vector<Motif> GameAnalyzer::detect_motifs(const std::string& fen, const std::string& uci) {
    Position pos;
    if (!pos.set_fen(fen)) throw std::invalid_argument("invalid FEN: " + fen);
    Move m = parse_uci_move(pos, uci);
    if (m.is_null()) throw std::invalid_argument("illegal move " + uci);
    std::vector<Motif> out;
    if (auto f = fork_after(pos, m)) out.push_back(*f);
    if (auto p = new_pin_or_skewer(pos, m)) out.push_back(*p);
    if (auto d = discovered_attack(pos, m)) out.push_back(*d);
    if (auto w = wins_material(pos, m)) out.push_back(*w);
    const Color us = pos.side_to_move();
    pos.make_move(m);
    for (const auto& h : hanging_pieces(pos, us)) out.push_back(h);
    if (auto br = back_rank_weakness(pos, us)) out.push_back(*br);
    MoveList replies;
    generate_legal(pos, replies);
    if (replies.size == 0 && pos.in_check()) out.push_back({"mate", {m.from(), m.to()}});
    return out;
}

}  // namespace coach
