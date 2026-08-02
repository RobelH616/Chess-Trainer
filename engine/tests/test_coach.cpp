#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>

#include "coach/analysis.h"
#include "coach/features.h"
#include "coach/motifs.h"
#include "coach/movegen.h"

using namespace coach;

static Move mv(Position& p, const char* uci) {
    Move m = parse_uci_move(p, uci);
    REQUIRE_FALSE(m.is_null());
    return m;
}

static bool has_tag(const std::vector<Motif>& ms, const std::string& tag) {
    return std::any_of(ms.begin(), ms.end(), [&](const Motif& m) { return m.tag == tag; });
}

TEST_CASE("win probability") {
    CHECK_THAT(win_probability(0), Catch::Matchers::WithinAbs(0.5, 1e-9));
    CHECK(win_probability(200) > 0.75);
    CHECK(win_probability(-200) < 0.25);
    // A 200cp drop costs far more win probability from level than when already +1000.
    CHECK((win_probability(0) - win_probability(-200)) > 5 * (win_probability(1000) - win_probability(800)));
}

TEST_CASE("classification thresholds") {
    AnalysisConfig c;
    CHECK(classify(0.05, c) == "ok");
    CHECK(classify(0.15, c) == "inaccuracy");
    CHECK(classify(0.25, c) == "mistake");
    CHECK(classify(0.45, c) == "blunder");
}

TEST_CASE("knight fork of king and rook") {
    Position p("r3k3/8/8/1N6/8/8/8/4K3 w - - 0 1");
    auto f = fork_after(p, mv(p, "b5c7"));
    REQUIRE(f);
    CHECK(f->squares[0] == C7);
    CHECK(std::count(f->squares.begin(), f->squares.end(), A8) == 1);
    CHECK(std::count(f->squares.begin(), f->squares.end(), E8) == 1);
    CHECK(p.fen() == "r3k3/8/8/1N6/8/8/8/4K3 w - - 0 1");  // restored
}

TEST_CASE("no fork when the forking piece is simply taken") {
    Position p("rb2k3/8/8/1N6/8/8/8/4K3 w - - 0 1");  // Bb8xc7
    CHECK_FALSE(fork_after(p, mv(p, "b5c7")));
}

TEST_CASE("pawn fork of two pieces") {
    Position p("4k3/8/8/2n1b3/8/2PP4/8/4K3 w - - 0 1");  // c3 defends d4
    REQUIRE(fork_after(p, mv(p, "d3d4")));
}

TEST_CASE("bishop pin against the king") {
    Position p("4k3/8/2n5/8/8/8/8/4KB2 w - - 0 1");
    auto m = new_pin_or_skewer(p, mv(p, "f1b5"));
    REQUIRE(m);
    CHECK(m->tag == "pin");
    CHECK(m->squares == std::vector<int>{B5, C6, E8});
}

TEST_CASE("rook skewer through the king") {
    Position p("8/8/8/q3k3/8/8/1K6/7R w - - 0 1");
    auto m = new_pin_or_skewer(p, mv(p, "h1h5"));
    REQUIRE(m);
    CHECK(m->tag == "skewer");
    CHECK(m->squares == std::vector<int>{H5, E5, A5});
}

TEST_CASE("discovered attack on the queen") {
    Position p("4q2k/8/8/8/4N3/8/8/K3R3 w - - 0 1");
    auto d = discovered_attack(p, mv(p, "e4c5"));
    REQUIRE(d);
    CHECK(d->squares == std::vector<int>{E1, E8, E4});
    Position q("4q2k/8/8/8/4N3/8/8/K3R3 w - - 0 1");
    CHECK_FALSE(discovered_attack(q, mv(q, "a1b1")));
}

TEST_CASE("hanging piece after a careless move") {
    Position p("4k3/8/8/3p4/8/4N3/8/4K3 w - - 0 1");
    GameAnalyzer ga(4);
    auto ms = ga.detect_motifs(p.fen(), "e3c4");
    CHECK(has_tag(ms, "hanging_piece"));
    auto safe = ga.detect_motifs(p.fen(), "e3g4");
    CHECK_FALSE(has_tag(safe, "hanging_piece"));
}

TEST_CASE("back-rank weakness") {
    CHECK(back_rank_weakness(Position("6k1/5ppp/8/8/8/8/8/R5K1 b - - 0 1"), BLACK));
    CHECK_FALSE(back_rank_weakness(Position("6k1/5pp1/7p/8/8/8/8/R5K1 b - - 0 1"), BLACK));
    CHECK_FALSE(back_rank_weakness(Position("6k1/5ppp/8/8/8/8/8/B5K1 b - - 0 1"), BLACK));  // no heavy piece
}

TEST_CASE("wins material") {
    Position p("4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1");
    CHECK(wins_material(p, mv(p, "d1d5")));
    Position d("4k3/2p5/3p4/8/8/8/3Q4/4K3 w - - 0 1");
    CHECK_FALSE(wins_material(d, mv(d, "d2d6")));
}

TEST_CASE("analysis: fool's mate blunder and mate opportunity") {
    GameAnalyzer ga(8);
    AnalysisConfig cfg;
    cfg.depth = 6;
    auto res = ga.analyse(START_FEN, {"f2f3", "e7e5", "g2g4", "d8h4"}, cfg);
    REQUIRE(res.size() == 4);
    CHECK(res[2].cls == "blunder");
    CHECK(has_tag(res[2].motifs, "allowed_mate"));
    CHECK(res[2].mover == WHITE);
    REQUIRE_FALSE(res[3].opportunities.empty());
    CHECK(res[3].opportunities[0].motif == "mate");
    CHECK(res[3].opportunities[0].taken);
    CHECK(res[3].cls == "ok");
}

TEST_CASE("analysis: missed fork") {
    GameAnalyzer ga(8);
    AnalysisConfig cfg;
    cfg.depth = 6;
    auto res = ga.analyse("r3k3/8/8/1N6/8/8/8/4K3 w - - 0 1", {"e1d2"}, cfg);
    REQUIRE(res.size() == 1);
    CHECK(move_to_uci(res[0].best) == "b5c7");
    CHECK(res[0].cls != "ok");
    CHECK(has_tag(res[0].motifs, "missed_fork"));
    bool fork_opp = false;
    for (auto& o : res[0].opportunities)
        if (o.motif == "fork") fork_opp = !o.taken;
    CHECK(fork_opp);
}

TEST_CASE("features: colour normalisation and similarity") {
    // The same structure for White and for Black (mirrored) must match exactly.
    Position w("4k3/pp3ppp/8/8/8/8/PP3PPP/4K3 w - - 0 1");
    Position b("4k3/pp3ppp/8/8/8/8/PP3PPP/4K3 b - - 0 1");
    auto fw = extract_features(w, WHITE), fb = extract_features(b, BLACK);
    CHECK_THAT(similarity(fw, fb), Catch::Matchers::WithinAbs(1.0, 1e-9));
    Position other(START_FEN);
    double s = similarity(fw, extract_features(other, WHITE));
    CHECK(s < 0.8);
    CHECK(s > 0.0);
    // Serialisation round trip.
    auto f2 = Features::deserialize(fw.serialize());
    CHECK(similarity(fw, f2) == similarity(fw, fw));
}

TEST_CASE("mistake index returns nearest first") {
    MistakeIndex idx;
    idx.add(1, extract_features(Position(START_FEN), WHITE));
    idx.add(2, extract_features(Position("4k3/pp3ppp/8/8/8/8/PP3PPP/4K3 w - - 0 1"), WHITE));
    idx.add(3, extract_features(Position("4k3/8/8/8/8/8/8/R3K3 w - - 0 1"), WHITE));
    auto q = idx.query(extract_features(Position("4k3/pp3pp1/7p/8/8/8/PP3PPP/4K3 w - - 0 1"), WHITE), 2);
    REQUIRE(q.size() == 2);
    CHECK(q[0].first == 2);
    idx.remove(2);
    CHECK(idx.size() == 2);
}
