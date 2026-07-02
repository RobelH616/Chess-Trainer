// perft [depth|"suite"] [fen...]
//   perft suite         run every standard position to full depth, with timing
//   perft 5             perft(5) from the start position, divided by root move
//   perft 4 <fen>       same, from a FEN
#include <chrono>
#include <cstdio>
#include <string>

#include "coach/perft.h"

using namespace coach;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
    std::string arg = argc > 1 ? argv[1] : "suite";
    if (arg == "suite") {
        int max_depth = argc > 2 ? std::stoi(argv[2]) : 99;
        bool all_ok = true;
        uint64_t total = 0;
        auto t0 = Clock::now();
        for (const auto& c : perft_suite()) {
            Position pos(c.fen);
            for (size_t d = 1; d <= c.counts.size() && int(d) <= max_depth; ++d) {
                uint64_t n = perft(pos, int(d));
                total += n;
                bool ok = n == c.counts[d - 1];
                all_ok &= ok;
                std::printf("%-20s d%zu %12llu %s\n", c.name, d, (unsigned long long)n,
                            ok ? "ok" : "MISMATCH");
            }
        }
        double s = std::chrono::duration<double>(Clock::now() - t0).count();
        std::printf("%s: %llu nodes in %.2fs (%.1f Mnps)\n", all_ok ? "ALL OK" : "FAILED",
                    (unsigned long long)total, s, total / s / 1e6);
        return all_ok ? 0 : 1;
    }
    int depth = std::stoi(arg);
    std::string fen;
    for (int i = 2; i < argc; ++i) fen += std::string(i > 2 ? " " : "") + argv[i];
    Position pos(fen.empty() ? START_FEN : fen);
    auto t0 = Clock::now();
    uint64_t total = 0;
    for (auto& [m, n] : perft_divide(pos, depth)) {
        std::printf("%s: %llu\n", move_to_uci(m).c_str(), (unsigned long long)n);
        total += n;
    }
    double s = std::chrono::duration<double>(Clock::now() - t0).count();
    std::printf("\nNodes: %llu (%.2fs)\n", (unsigned long long)total, s);
}
