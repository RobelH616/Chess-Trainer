// UCI front end for the coach engine. Standard commands plus:
//   d            print the board
//   eval         print the evaluation broken into terms
//   perft N      perft divide from the current position
//   setoption name SteerMargin value N     (centipawns; 0 disables steering)
//   setoption name CoachTargets value ...  (set by the backend; see libcoach)
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include "coach/eval.h"
#include "coach/features.h"
#include "coach/perft.h"
#include "coach/search.h"

using namespace coach;

namespace {

std::mutex out_mutex;
void send(const std::string& s) {
    std::lock_guard<std::mutex> lock(out_mutex);
    std::cout << s << std::endl;
}

std::string score_str(int s) {
    return is_mate_score(s) ? "mate " + std::to_string(mate_in(s)) : "cp " + std::to_string(s);
}

void print_info(const SearchInfo& info, int shown_pvs) {
    int64_t nps = info.time_ms > 0 ? int64_t(info.nodes * 1000 / info.time_ms) : 0;
    for (size_t i = 0; i < info.lines.size() && int(i) < shown_pvs; ++i) {
        const PvLine& l = info.lines[i];
        std::ostringstream o;
        o << "info depth " << info.depth << " seldepth " << info.seldepth << " multipv " << i + 1
          << " score " << score_str(l.score) << " nodes " << info.nodes << " nps " << nps
          << " hashfull " << info.hashfull << " time " << info.time_ms << " pv";
        for (Move m : l.pv) o << ' ' << move_to_uci(m);
        send(o.str());
    }
}

struct Engine {
    Position pos;
    Search search{16};
    std::thread worker;
    int multipv = 1;
    MistakeIndex targets;  // from CoachTargets: the player's overdue mistakes

    // "hex:weight,hex:weight,..." where hex is a serialised Features blob.
    void parse_targets(const std::string& value) {
        targets.clear();
        std::istringstream in(value);
        std::string item;
        int64_t id = 0;
        while (std::getline(in, item, ',')) {
            auto colon = item.find(':');
            std::string hex = item.substr(0, colon);
            double w = colon == std::string::npos ? 1.0 : std::atof(item.c_str() + colon + 1);
            if (hex.size() != 2 * Features::BYTES) continue;
            std::string blob;
            for (size_t i = 0; i < hex.size(); i += 2) blob += char(std::stoi(hex.substr(i, 2), nullptr, 16));
            targets.add(id++, Features::deserialize(blob), w);
        }
        send("info string coach targets " + std::to_string(targets.size()));
    }

    void join() {
        if (worker.joinable()) worker.join();
    }

    void set_position(std::istringstream& in) {
        std::string tok, fen;
        in >> tok;
        if (tok == "startpos") {
            fen = START_FEN;
            in >> tok;  // "moves" or nothing
        } else if (tok == "fen") {
            while (in >> tok && tok != "moves") fen += tok + " ";
        } else {
            return;
        }
        pos = Position(fen);
        while (in >> tok) {
            Move m = parse_uci_move(pos, tok);
            if (m.is_null()) {
                send("info string illegal move " + tok);
                break;
            }
            pos.make_move(m);
        }
    }

    void go(std::istringstream& in) {
        SearchLimits lim;
        lim.multipv = multipv;
        std::string tok;
        bool any_limit = false;
        while (in >> tok) {
            if (tok == "depth") in >> lim.depth, any_limit = true;
            else if (tok == "movetime") in >> lim.movetime_ms, any_limit = true;
            else if (tok == "wtime") in >> lim.time_ms[WHITE], any_limit = true;
            else if (tok == "btime") in >> lim.time_ms[BLACK], any_limit = true;
            else if (tok == "winc") in >> lim.inc_ms[WHITE];
            else if (tok == "binc") in >> lim.inc_ms[BLACK];
            else if (tok == "movestogo") in >> lim.movestogo;
            else if (tok == "nodes") in >> lim.nodes, any_limit = true;
            else if (tok == "infinite") lim.infinite = true, any_limit = true;
            else if (tok == "perft") {
                int d = 1;
                in >> d;
                uint64_t total = 0;
                for (auto& [m, n] : perft_divide(pos, d)) {
                    send(move_to_uci(m) + ": " + std::to_string(n));
                    total += n;
                }
                send("\nNodes searched: " + std::to_string(total));
                return;
            }
        }
        if (!any_limit) lim.depth = 8;
        lim.depth = std::clamp(lim.depth, 1, MAX_PLY - 1);
        join();
        Position root = pos;
        int shown = multipv;
        if (targets.size() && search.steer_margin_cp > 0) {
            // The player is the side *not* to move at the root (the engine is to move).
            const Color player = ~root.side_to_move();
            search.steer_fn = [this, player](const Position& end, const PvLine&) {
                return targets.best_score(extract_features(end, player));
            };
        } else {
            search.steer_fn = nullptr;
        }
        worker = std::thread([this, root, lim, shown] {
            SearchResult r = search.go(root, lim, [shown](const SearchInfo& i) { print_info(i, shown); });
            if (r.steered) send("info string steered");
            std::string out = "bestmove " + move_to_uci(r.best);
            if (!r.ponder.is_null()) out += " ponder " + move_to_uci(r.ponder);
            send(out);
        });
    }

    void setoption(std::istringstream& in) {
        std::string tok, name, value;
        in >> tok;  // "name"
        while (in >> tok && tok != "value") name += (name.empty() ? "" : " ") + tok;
        std::getline(in, value);
        if (!value.empty() && value[0] == ' ') value.erase(0, 1);
        if (name == "Hash") search.set_hash(std::stoul(value));
        else if (name == "MultiPV") multipv = std::clamp(std::stoi(value), 1, 64);
        else if (name == "SteerMargin") search.steer_margin_cp = std::max(0, std::stoi(value));
        else if (name == "CoachTargets") parse_targets(value == "<empty>" ? "" : value);
    }

    void loop() {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::istringstream in(line);
            std::string cmd;
            in >> cmd;
            if (cmd == "uci") {
                send("id name ChessCoach 0.1");
                send("id author chess-coach");
                send("option name Hash type spin default 16 min 1 max 4096");
                send("option name MultiPV type spin default 1 min 1 max 64");
                send("option name SteerMargin type spin default 0 min 0 max 300");
                send("option name CoachTargets type string default <empty>");
                send("uciok");
            } else if (cmd == "isready") {
                send("readyok");
            } else if (cmd == "ucinewgame") {
                join();
                search.new_game();
            } else if (cmd == "position") {
                join();
                set_position(in);
            } else if (cmd == "go") {
                go(in);
            } else if (cmd == "stop") {
                search.stop();
                join();
            } else if (cmd == "setoption") {
                join();
                setoption(in);
            } else if (cmd == "d") {
                send(pos.pretty());
            } else if (cmd == "eval") {
                EvalTerms t = evaluate_terms(pos);
                std::ostringstream o;
                o << "material+psqt " << t.material_psqt << "\nmobility " << t.mobility << "\npawns "
                  << t.pawn_structure << "\nking safety " << t.king_safety << "\nbishop pair " << t.bishop_pair
                  << "\ntempo " << t.tempo << "\nphase " << t.phase << "/24\ntotal (white) " << t.total();
                send(o.str());
            } else if (cmd == "quit") {
                search.stop();
                join();
                return;
            }
        }
        search.stop();
        join();
    }
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    Engine engine;
    engine.loop();
}
