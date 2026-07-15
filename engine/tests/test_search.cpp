#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cctype>
#include <sstream>

#include "coach/eval.h"
#include "coach/perft.h"
#include "coach/search.h"
#include "coach/see.h"

using namespace coach;

// Colour-flip a FEN (mirror ranks, swap case, swap side, castling and ep).
static std::string mirror_fen(const std::string& fen) {
    std::istringstream in(fen);
    std::string board, side, castling, ep, half, full;
    in >> board >> side >> castling >> ep >> half >> full;
    std::vector<std::string> ranks;
    std::string r;
    for (char c : board) {
        if (c == '/') ranks.push_back(r), r.clear();
        else r += char(std::isalpha((unsigned char)c) ? (std::isupper((unsigned char)c) ? std::tolower(c) : std::toupper(c)) : c);
    }
    ranks.push_back(r);
    std::reverse(ranks.begin(), ranks.end());
    std::string out;
    for (size_t i = 0; i < ranks.size(); ++i) out += (i ? "/" : "") + ranks[i];
    std::string c2;
    for (char c : castling) c2 += c == '-' ? '-' : char(std::isupper((unsigned char)c) ? std::tolower(c) : std::toupper(c));
    std::sort(c2.begin(), c2.end());  // uppercase before lowercase
    if (ep != "-") ep[1] = ep[1] == '3' ? '6' : '3';
    return out + (side == "w" ? " b " : " w ") + c2 + " " + ep + " " + half + " " + full;
}

TEST_CASE("evaluation is colour-symmetric") {
    for (const auto& c : perft_suite()) {
        Position a(c.fen), b(mirror_fen(c.fen));
        INFO(c.fen << "  vs  " << mirror_fen(c.fen));
        CHECK(evaluate(a) == evaluate(b));
    }
}

TEST_CASE("start position is roughly level") {
    Position pos;
    CHECK(std::abs(evaluate(pos)) < 40);
}

TEST_CASE("SEE (Chess Programming Wiki examples)") {
    Position a("1k1r4/1pp4p/p7/4p3/8/P5P1/1PP4P/2K1R3 w - - 0 1");
    CHECK(see(a, parse_uci_move(a, "e1e5")) == 100);
    Position b("1k1r3q/1ppn3p/p4b2/4p3/8/P2N2P1/1PP1R1BP/2K1Q3 w - - 0 1");
    CHECK(see(b, parse_uci_move(b, "d3e5")) == 100 - 320);
    Position c("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1");  // pawn takes undefended pawn
    CHECK(see(c, parse_uci_move(c, "e4d5")) == 100);
    Position d("4k3/2p5/3p4/8/8/8/3Q4/4K3 w - - 0 1");  // queen takes defended pawn
    CHECK(see(d, parse_uci_move(d, "d2d6")) == 100 - 900);
}

static SearchResult search_fen(const std::string& fen, int depth, int multipv = 1) {
    Search s(8);
    SearchLimits lim;
    lim.depth = depth;
    lim.multipv = multipv;
    return s.go(Position(fen), lim);
}

TEST_CASE("finds mate in one") {
    auto r = search_fen("r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 4 4", 4);
    CHECK(move_to_uci(r.best) == "f3f7");
    CHECK(mate_in(r.lines[0].score) == 1);
    auto r2 = search_fen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", 4);
    CHECK(move_to_uci(r2.best) == "d1d8");
}

TEST_CASE("finds mate in two") {
    // Rook ladder: 1.Ra7 (or Rb7) Kg8 2.Rb8# (Ra8#); no mate in one exists.
    auto r = search_fen("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 6);
    INFO(move_to_uci(r.best));
    CHECK(is_mate_score(r.lines[0].score));
    CHECK(mate_in(r.lines[0].score) == 2);
}

TEST_CASE("wins hanging queen") {
    auto r = search_fen("4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1", 5);
    CHECK(move_to_uci(r.best) == "d1d5");
}

TEST_CASE("does not stalemate when winning") {
    // Qc7 / Qb6 stalemates; any sane search keeps the win.
    auto r = search_fen("k7/8/1K6/8/8/8/8/2Q5 w - - 0 1", 6);
    Position p("k7/8/1K6/8/8/8/8/2Q5 w - - 0 1");
    p.make_move(r.best);
    MoveList l;
    generate_legal(p, l);
    CHECK((l.size > 0 || p.in_check()));
}

TEST_CASE("MultiPV returns distinct lines best-first") {
    auto r = search_fen(START_FEN, 5, 4);
    REQUIRE(r.lines.size() == 4);
    for (size_t i = 1; i < r.lines.size(); ++i) {
        CHECK(r.lines[i].score <= r.lines[i - 1].score);
        CHECK(r.lines[i].pv[0] != r.lines[0].pv[0]);
    }
}

TEST_CASE("steering never exceeds the margin") {
    Search s(8);
    s.steer_margin_cp = 30;
    s.steer_candidates = 6;
    // Prefer lines ending with the white queen on the board's left half: arbitrary but deterministic.
    s.steer_fn = [](const Position& end, const PvLine&) {
        return double(popcount(end.pieces(WHITE, KNIGHT) & (FILE_A | (FILE_A << 1) | (FILE_A << 2))));
    };
    SearchLimits lim;
    lim.depth = 5;
    auto r = s.go(Position(), lim);
    int chosen_score = -INF;
    for (auto& l : r.lines)
        if (l.pv[0] == r.best) chosen_score = l.score;
    CHECK(chosen_score >= r.lines[0].score - 30);
}
