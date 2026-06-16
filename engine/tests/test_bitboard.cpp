#include <catch2/catch_test_macros.hpp>

#include "coach/bitboard.h"

using namespace coach;

TEST_CASE("leaper tables") {
    attacks::init();
    CHECK(popcount(attacks::knight(A1)) == 2);
    CHECK(popcount(attacks::knight(D4)) == 8);
    CHECK(popcount(attacks::king(A1)) == 3);
    CHECK(popcount(attacks::king(E4)) == 8);
    CHECK(attacks::pawn(WHITE, E4) == (square_bb(D5) | square_bb(F5)));
    CHECK(attacks::pawn(BLACK, A5) == square_bb(B4));
}

TEST_CASE("magic lookups match ray loops for random occupancies") {
    attacks::init();
    uint64_t s = 12345;
    auto rnd = [&] {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    };
    for (int i = 0; i < 20000; ++i) {
        Bitboard occ = rnd() & rnd();  // ~25% density
        int sq = int(rnd() % 64);
        REQUIRE(attacks::rook(sq, occ) == attacks::rook_slow(sq, occ));
        REQUIRE(attacks::bishop(sq, occ) == attacks::bishop_slow(sq, occ));
    }
}

TEST_CASE("between and line") {
    attacks::init();
    CHECK(attacks::BETWEEN[A1][D4] == (square_bb(B2) | square_bb(C3)));
    CHECK(attacks::BETWEEN[A1][A4] == (square_bb(A2) | square_bb(A3)));
    CHECK(attacks::BETWEEN[A1][B3] == 0);
    CHECK(attacks::LINE[A1][C3] & square_bb(H8));
    CHECK(attacks::LINE[A1][B3] == 0);
}
