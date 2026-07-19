// Tactics test: epd <file> [movetime_ms] [max_positions]
// Each line: "<fen 4 fields> bm <SAN...>; id ..." (or "am" = avoid move).
// Prints solved/total; failures listed with the engine's choice.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "coach/san.h"
#include "coach/search.h"

using namespace coach;

static std::vector<std::string> field(const std::string& ops, const std::string& key) {
    std::vector<std::string> out;
    auto p = ops.find(key + " ");
    if (p == std::string::npos) return out;
    auto end = ops.find(';', p);
    std::istringstream in(ops.substr(p + key.size() + 1, end - p - key.size() - 1));
    std::string t;
    while (in >> t) out.push_back(t);
    return out;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: epd <file> [movetime_ms] [max]\n");
        return 2;
    }
    const int64_t movetime = argc > 2 ? std::stoll(argv[2]) : 1000;
    const int max = argc > 3 ? std::stoi(argv[3]) : 1 << 30;
    std::ifstream f(argv[1]);
    std::string line;
    int total = 0, solved = 0;
    Search search(64);
    while (std::getline(f, line) && total < max) {
        std::istringstream in(line);
        std::string b, s, c, e;
        if (!(in >> b >> s >> c >> e)) continue;
        std::string ops;
        std::getline(in, ops);
        std::string fen = b + " " + s + " " + c + " " + e + " 0 1";
        Position pos(fen);
        auto bm = field(ops, "bm"), am = field(ops, "am");
        std::string id = "?";
        auto ids = field(ops, "id");
        if (!ids.empty()) id = ids[0];
        search.new_game();
        SearchLimits lim;
        lim.movetime_ms = movetime;
        SearchResult r = search.go(pos, lim);
        Position p2 = pos;
        std::string got = to_san(p2, r.best);
        auto strip = [](std::string x) {
            while (!x.empty() && (x.back() == '+' || x.back() == '#' || x.back() == '!' || x.back() == '?')) x.pop_back();
            return x;
        };
        bool ok = false;
        if (!bm.empty())
            for (auto& m : bm) ok |= strip(m) == strip(got);
        if (!am.empty()) {
            ok = true;
            for (auto& m : am) ok &= strip(m) != strip(got);
        }
        ++total;
        solved += ok;
        if (!ok) std::printf("FAIL %s: played %s, expected %s%s\n", id.c_str(), got.c_str(), am.empty() ? "" : "not ",
                             (am.empty() ? bm : am)[0].c_str());
    }
    std::printf("solved %d / %d at %lld ms/position\n", solved, total, (long long)movetime);
}
