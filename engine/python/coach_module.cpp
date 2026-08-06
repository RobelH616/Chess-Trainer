// nanobind bindings: libcoach as the Python module `_coach`.
// Long-running calls (search) release the GIL so the web server stays responsive.
#include <nanobind/nanobind.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>
#include <nanobind/stl/pair.h>

#include <cmath>
#include <memory>
#include <stdexcept>

#include "coach/analysis.h"
#include "coach/eval.h"
#include "coach/features.h"
#include "coach/motifs.h"
#include "coach/movegen.h"
#include "coach/search.h"
#include "coach/san.h"
#include "coach/see.h"

namespace nb = nanobind;
using namespace nb::literals;
using namespace coach;

namespace {

Position from_fen(const std::string& fen) {
    Position p;
    if (!p.set_fen(fen)) throw std::invalid_argument("invalid FEN: " + fen);
    return p;
}

Move need_move(Position& pos, const std::string& uci) {
    Move m = parse_uci_move(pos, uci);
    if (m.is_null()) throw std::invalid_argument("illegal move " + uci + " in " + pos.fen());
    return m;
}

// A game in progress: a Position plus convenient move/notation helpers.
class Board {
public:
    explicit Board(const std::string& fen) : start_fen_(fen), pos_(from_fen(fen)) {}

    std::string fen() const { return pos_.fen(); }
    std::string start_fen() const { return start_fen_; }
    std::string turn() const { return pos_.side_to_move() == WHITE ? "w" : "b"; }
    bool is_check() const { return pos_.in_check(); }
    int ply() const { return int(moves_.size()); }
    std::vector<std::string> moves() const { return moves_; }

    std::vector<std::string> legal_moves() {
        MoveList l;
        generate_legal(pos_, l);
        std::vector<std::string> out;
        for (Move m : l) out.push_back(move_to_uci(m));
        return out;
    }
    std::string san(const std::string& uci) { return to_san(pos_, need_move(pos_, uci)); }
    std::string push_uci(const std::string& uci) {  // returns SAN
        Move m = need_move(pos_, uci);
        std::string s = to_san(pos_, m);
        pos_.make_move(m);
        moves_.push_back(uci);
        return s;
    }
    std::string push_san(const std::string& san) {  // returns UCI
        Move m = parse_san(pos_, san);
        if (m.is_null()) throw std::invalid_argument("illegal SAN " + san + " in " + pos_.fen());
        pos_.make_move(m);
        moves_.push_back(move_to_uci(m));
        return moves_.back();
    }
    void pop() {
        if (moves_.empty()) throw std::out_of_range("no move to undo");
        pos_.unmake_move();
        moves_.pop_back();
    }
    std::string status() { return status_name(game_status(pos_)); }

    Position& position() { return pos_; }

private:
    std::string start_fen_;
    Position pos_;
    std::vector<std::string> moves_;
};

nb::dict line_to_dict(const Position& root, const PvLine& l) {
    nb::dict d;
    // Scores are reported from the side to move at the root; callers convert.
    if (is_mate_score(l.score)) {
        d["mate"] = mate_in(l.score);
        d["cp"] = nb::none();
    } else {
        d["mate"] = nb::none();
        d["cp"] = l.score;
    }
    d["depth"] = l.depth;
    std::vector<std::string> uci, san;
    Position p = root;
    for (Move m : l.pv) {
        uci.push_back(move_to_uci(m));
        san.push_back(to_san(p, m));
        p.make_move(m);
    }
    d["pv"] = uci;
    d["pv_san"] = san;
    return d;
}

// Reusable searcher (keeps its transposition table between calls).
class Analyzer {
public:
    explicit Analyzer(size_t hash_mb) : search_(std::make_unique<Search>(hash_mb)) {}

    nb::dict analyse(const std::string& fen, const std::vector<std::string>& moves, int depth,
                     int64_t movetime_ms, int multipv, uint64_t nodes) {
        Position pos = from_fen(fen);
        for (const auto& u : moves) pos.make_move(need_move(pos, u));
        SearchLimits lim;
        lim.depth = std::clamp(depth > 0 ? depth : MAX_PLY - 1, 1, MAX_PLY - 1);
        lim.movetime_ms = movetime_ms;
        lim.multipv = std::max(1, multipv);
        lim.nodes = nodes;
        if (depth <= 0 && movetime_ms <= 0 && nodes == 0) lim.depth = 10;
        SearchResult r;
        {
            nb::gil_scoped_release release;
            r = search_->go(pos, lim);
        }
        nb::dict out;
        out["fen"] = pos.fen();
        out["best"] = r.best.is_null() ? nb::object(nb::none()) : nb::cast(move_to_uci(r.best));
        out["depth"] = r.depth;
        out["nodes"] = r.nodes;
        nb::list lines;
        for (const auto& l : r.lines) lines.append(line_to_dict(pos, l));
        out["lines"] = lines;
        return out;
    }
    void stop() { search_->stop(); }
    void new_game() { search_->new_game(); }

private:
    std::unique_ptr<Search> search_;
};


nb::list motifs_to_list(const std::vector<Motif>& ms) {
    nb::list l;
    for (const auto& m : ms) {
        nb::dict d;
        d["tag"] = m.tag;
        std::vector<std::string> sq;
        for (int s : m.squares) sq.push_back(square_name(s));
        d["squares"] = sq;
        l.append(d);
    }
    return l;
}

std::vector<std::string> line_uci(const std::vector<Move>& line) {
    std::vector<std::string> out;
    for (Move m : line) out.push_back(move_to_uci(m));
    return out;
}

std::vector<std::string> line_san(const std::string& fen, const std::vector<Move>& line) {
    Position p;
    p.set_fen(fen);
    std::vector<std::string> out;
    for (Move m : line) {
        out.push_back(to_san(p, m));
        p.make_move(m);
    }
    return out;
}

// Python-facing game analyser (holds its own search + hash table).
class PyGameAnalyzer {
public:
    explicit PyGameAnalyzer(size_t hash_mb) : ga_(std::make_unique<GameAnalyzer>(hash_mb)) {}

    nb::list analyse(const std::string& start_fen, const std::vector<std::string>& moves, int depth,
                     int64_t movetime_ms, uint64_t nodes, double inaccuracy, double mistake, double blunder) {
        AnalysisConfig cfg;
        cfg.depth = std::clamp(depth, 1, MAX_PLY - 1);
        cfg.movetime_ms = movetime_ms;
        cfg.nodes = nodes;
        cfg.inaccuracy = inaccuracy;
        cfg.mistake = mistake;
        cfg.blunder = blunder;
        std::vector<MoveAnalysis> res;
        {
            nb::gil_scoped_release release;
            res = ga_->analyse(start_fen, moves, cfg);
        }
        nb::list out;
        for (const auto& a : res) {
            nb::dict d;
            d["ply"] = a.ply;
            d["fen_before"] = a.fen_before;
            d["mover"] = a.mover == WHITE ? "w" : "b";
            d["played"] = move_to_uci(a.played);
            Position p;
            p.set_fen(a.fen_before);
            d["played_san"] = to_san(p, a.played);
            d["best"] = move_to_uci(a.best);
            d["best_san"] = to_san(p, a.best);
            d["best_line"] = line_uci(a.best_line);
            d["best_line_san"] = line_san(a.fen_before, a.best_line);
            Position after = p;
            after.make_move(a.played);
            d["refutation"] = line_uci(a.refutation);
            d["refutation_san"] = line_san(after.fen(), a.refutation);
            d["cp_before"] = a.cp_before;
            d["cp_after"] = a.cp_after;
            d["wp_before"] = a.wp_before;
            d["wp_after"] = a.wp_after;
            d["class"] = a.cls;
            d["phase"] = a.phase;
            d["motifs"] = motifs_to_list(a.motifs);
            nb::list opps;
            for (const auto& o : a.opportunities) {
                nb::dict od;
                od["motif"] = o.motif;
                od["taken"] = o.taken;
                std::vector<std::string> sq;
                for (int s : o.squares) sq.push_back(square_name(s));
                od["squares"] = sq;
                opps.append(od);
            }
            d["opportunities"] = opps;
            out.append(d);
        }
        return out;
    }

    nb::list detect(const std::string& fen, const std::string& uci) { return motifs_to_list(ga_->detect_motifs(fen, uci)); }
    void stop() { ga_->stop(); }

private:
    std::unique_ptr<GameAnalyzer> ga_;
};

Color colour_arg(const std::string& c, const Position& p) {
    if (c == "w" || c == "white") return WHITE;
    if (c == "b" || c == "black") return BLACK;
    return p.side_to_move();  // default: the side to move
}

nb::bytes features_blob(const std::string& fen, const std::string& colour, const std::vector<std::string>& tags) {
    Position p = from_fen(fen);
    std::string s = extract_features(p, colour_arg(colour, p), tags).serialize();
    return nb::bytes(s.data(), s.size());
}

Features blob_to_features(nb::bytes b) { return Features::deserialize(std::string(b.c_str(), b.size())); }

}  // namespace

NB_MODULE(_coach, m) {
    m.doc() = "libcoach: chess engine core and coaching analysis";
    m.attr("START_FEN") = START_FEN;

    nb::class_<Board>(m, "Board")
        .def(nb::init<const std::string&>(), "fen"_a = START_FEN)
        .def("fen", &Board::fen)
        .def("start_fen", &Board::start_fen)
        .def("turn", &Board::turn)
        .def("is_check", &Board::is_check)
        .def("ply", &Board::ply)
        .def("moves", &Board::moves)
        .def("legal_moves", &Board::legal_moves)
        .def("san", &Board::san, "uci"_a)
        .def("push_uci", &Board::push_uci, "uci"_a)
        .def("push_san", &Board::push_san, "san"_a)
        .def("pop", &Board::pop)
        .def("status", &Board::status);

    nb::class_<Analyzer>(m, "Analyzer")
        .def(nb::init<size_t>(), "hash_mb"_a = 32)
        .def("analyse", &Analyzer::analyse, "fen"_a, "moves"_a = std::vector<std::string>{}, "depth"_a = 0,
             "movetime_ms"_a = 0, "multipv"_a = 1, "nodes"_a = 0,
             "Search a position. Scores are from the side to move after `moves`.")
        .def("stop", &Analyzer::stop)
        .def("new_game", &Analyzer::new_game);

    nb::class_<PyGameAnalyzer>(m, "GameAnalyzer")
        .def(nb::init<size_t>(), "hash_mb"_a = 32)
        .def("analyse", &PyGameAnalyzer::analyse, "start_fen"_a, "moves"_a, "depth"_a = 10, "movetime_ms"_a = 0,
             "nodes"_a = 0, "inaccuracy"_a = 0.10, "mistake"_a = 0.20, "blunder"_a = 0.30,
             "Analyse a game given as UCI moves. Per-move dicts; cp/wp are from the mover's point of view.")
        .def("detect_motifs", &PyGameAnalyzer::detect, "fen"_a, "uci"_a)
        .def("stop", &PyGameAnalyzer::stop);

    m.def("motif_tags", &motif_tags);

    m.def("features", &features_blob, "fen"_a, "colour"_a = "", "motifs"_a = std::vector<std::string>{},
          "Serialised similarity features of a position from `colour`'s point of view (default: side to move).");

    m.def("similarity", [](nb::bytes a, nb::bytes b) { return similarity(blob_to_features(a), blob_to_features(b)); },
          "a"_a, "b"_a);

    nb::class_<MistakeIndex>(m, "MistakeIndex")
        .def(nb::init<>())
        .def("add", [](MistakeIndex& idx, int64_t id, nb::bytes f, double w) { idx.add(id, blob_to_features(f), w); },
             "id"_a, "features"_a, "weight"_a = 1.0)
        .def("remove", &MistakeIndex::remove, "id"_a)
        .def("clear", &MistakeIndex::clear)
        .def("__len__", &MistakeIndex::size)
        .def("query", [](const MistakeIndex& idx, nb::bytes f, size_t k) { return idx.query(blob_to_features(f), k); },
             "features"_a, "k"_a = 5)
        .def("similar", [](const MistakeIndex& idx, const std::string& fen, size_t k, const std::string& colour) {
                 Position p = from_fen(fen);
                 return idx.query(extract_features(p, colour_arg(colour, p)), k);
             }, "fen"_a, "k"_a = 5, "colour"_a = "",
             "k most similar stored mistakes to a position: [(id, score)].");

    m.def("evaluate", [](const std::string& fen) {
        Position p = from_fen(fen);
        EvalTerms t = evaluate_terms(p);
        nb::dict d;
        d["material_psqt"] = t.material_psqt;
        d["mobility"] = t.mobility;
        d["pawn_structure"] = t.pawn_structure;
        d["king_safety"] = t.king_safety;
        d["bishop_pair"] = t.bishop_pair;
        d["tempo"] = t.tempo;
        d["phase"] = t.phase;
        d["total"] = t.total();  // White's point of view
        return d;
    }, "fen"_a);

    m.def("see", [](const std::string& fen, const std::string& uci) {
        Position p = from_fen(fen);
        return see(p, need_move(p, uci));
    }, "fen"_a, "uci"_a);

    m.def("win_probability", [](double cp) { return 1.0 / (1.0 + std::pow(10.0, -cp / 400.0)); }, "cp"_a,
          "Win probability for a centipawn score: 1 / (1 + 10^(-cp/400)).");
}
