#include <catch2/catch_test_macros.hpp>

#include "coach/perft.h"

using namespace coach;

// Fast enough for every CI run: each position up to ~10M nodes.
// The full-depth suite (~800M nodes) runs via `perft suite`.
TEST_CASE("perft suite (shallow)") {
    for (const auto& c : perft_suite()) {
        Position pos(c.fen);
        for (size_t d = 1; d <= c.counts.size(); ++d) {
            if (c.counts[d - 1] > 10'000'000) break;
            INFO(c.name << " depth " << d);
            CHECK(perft(pos, int(d)) == c.counts[d - 1]);
        }
    }
}

// Tricky edge cases (en passant discovered checks, castling through check,
// promotions) from well-known perft test collections.
TEST_CASE("perft edge cases") {
    struct Case { const char* fen; int depth; uint64_t nodes; };
    const Case cases[] = {
        {"3k4/3p4/8/K1P4r/8/8/8/8 b - - 0 1", 6, 1134888},        // avoid illegal ep
        {"8/8/4k3/8/2p5/8/B2P2K1/8 w - - 0 1", 6, 1015133},       // avoid illegal ep
        {"8/8/1k6/2b5/2pP4/8/5K2/8 b - d3 0 1", 6, 1440467},      // ep capture checks opponent
        {"5k2/8/8/8/8/8/8/4K2R w K - 0 1", 6, 661072},            // short castling gives check
        {"3k4/8/8/8/8/8/8/R3K3 w Q - 0 1", 6, 803711},            // long castling gives check
        {"r3k2r/1b4bq/8/8/8/8/7B/R3K2R w KQkq - 0 1", 4, 1274206}, // castle rights
        {"r3k2r/8/3Q4/8/8/5q2/8/R3K2R b KQkq - 0 1", 4, 1720476},  // castling prevented
        {"2K2r2/4P3/8/8/8/8/8/3k4 w - - 0 1", 6, 3821001},        // promote out of check
        {"8/8/1P2K3/8/2n5/1q6/8/5k2 b - - 0 1", 5, 1004658},      // discovered check
        {"4k3/1P6/8/8/8/8/K7/8 w - - 0 1", 6, 217342},            // promote to give check
        {"8/P1k5/K7/8/8/8/8/8 w - - 0 1", 6, 92683},              // underpromote to check
        {"K1k5/8/P7/8/8/8/8/8 w - - 0 1", 6, 2217},               // self stalemate
        {"8/k1P5/8/1K6/8/8/8/8 w - - 0 1", 7, 567584},            // stalemate & checkmate
        {"8/8/2k5/5q2/5n2/8/5K2/8 b - - 0 1", 4, 23527},          // stalemate & checkmate
    };
    for (const auto& c : cases) {
        Position pos(c.fen);
        INFO(c.fen);
        CHECK(perft(pos, c.depth) == c.nodes);
    }
}
