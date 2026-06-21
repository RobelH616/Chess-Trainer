#include <catch2/catch_test_macros.hpp>

#include "coach/movegen.h"
#include "coach/perft.h"

using namespace coach;

TEST_CASE("FEN round trip") {
    for (const auto& c : perft_suite()) {
        Position pos(c.fen);
        CHECK(pos.fen() == c.fen);
    }
}

TEST_CASE("malformed FEN is rejected and leaves position unchanged") {
    Position pos;
    CHECK_FALSE(pos.set_fen("not a fen"));
    CHECK_FALSE(pos.set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP w KQkq - 0 1"));
    CHECK_FALSE(pos.set_fen("8/8/8/8/8/8/8/8 w - - 0 1"));  // no kings
    CHECK(pos.fen() == START_FEN);
}

// Walk the tree; after every make/unmake the incremental hash and FEN must be restored
// and the incremental hash must equal a from-scratch recomputation.
static void check_tree(Position& pos, int depth) {
    REQUIRE(pos.hash() == pos.compute_hash());
    if (depth == 0) return;
    MoveList list;
    generate_legal(pos, list);
    for (Move m : list) {
        std::string before = pos.fen();
        Key h = pos.hash();
        pos.make_move(m);
        check_tree(pos, depth - 1);
        pos.unmake_move();
        REQUIRE(pos.fen() == before);
        REQUIRE(pos.hash() == h);
    }
}

TEST_CASE("make/unmake restores state and hash stays consistent") {
    for (const auto& c : perft_suite()) {
        Position pos(c.fen);
        check_tree(pos, 3);
    }
}

TEST_CASE("transpositions hash equal") {
    Position a, b;
    for (auto s : {"g1f3", "g8f6", "b1c3"}) a.make_move(parse_uci_move(a, s));
    for (auto s : {"b1c3", "g8f6", "g1f3"}) b.make_move(parse_uci_move(b, s));
    CHECK(a.hash() == b.hash());
}

TEST_CASE("repetition detection") {
    Position pos;
    for (auto s : {"g1f3", "g8f6", "f3g1", "f6g8"}) pos.make_move(parse_uci_move(pos, s));
    CHECK(pos.is_repetition());
    pos = Position();
    for (auto s : {"e2e4", "e7e5", "g1f3"}) pos.make_move(parse_uci_move(pos, s));
    CHECK_FALSE(pos.is_repetition());
}

TEST_CASE("null move restores state") {
    Position pos("rnbqkbnr/ppp1pppp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3");
    std::string fen = pos.fen();
    Key h = pos.hash();
    pos.make_null();
    CHECK(pos.side_to_move() == BLACK);
    CHECK(pos.hash() == pos.compute_hash());
    pos.unmake_null();
    CHECK(pos.fen() == fen);
    CHECK(pos.hash() == h);
}

TEST_CASE("UCI move parsing") {
    Position pos;
    CHECK(move_to_uci(parse_uci_move(pos, "e2e4")) == "e2e4");
    CHECK(parse_uci_move(pos, "e2e5").is_null());
    Position promo("8/P7/8/8/8/8/8/k6K w - - 0 1");
    Move m = parse_uci_move(promo, "a7a8n");
    REQUIRE_FALSE(m.is_null());
    CHECK(m.promotion_type() == KNIGHT);
}
