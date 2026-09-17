"""Self-play stress test: the engine plays itself from random openings.

Fails if the engine crashes, hangs, or returns a move that is not in its own
legal move list. Not a strength test; use fastchess + SPRT for that (see README).

    python tools/selfplay.py engine/build/coach_uci.exe --games 20 --movetime 30
"""
import argparse
import os
import random
import subprocess
import sys


class Engine:
    def __init__(self, path):
        self.p = subprocess.Popen([os.path.abspath(path)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.send("uci")
        self.wait_for("uciok")

    def send(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()

    def wait_for(self, prefix):
        lines = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError("engine exited")
            line = line.strip()
            lines.append(line)
            if line.startswith(prefix):
                return lines

    def legal_moves(self, moves):
        self.send("position startpos moves " + " ".join(moves))
        self.send("go perft 1")
        out = self.wait_for("Nodes searched")
        return [l.split(":")[0] for l in out if ":" in l and not l.startswith("Nodes")]

    def best(self, moves, movetime):
        self.send("position startpos moves " + " ".join(moves))
        self.send(f"go movetime {movetime}")
        return self.wait_for("bestmove")[-1].split()[1]

    def quit(self):
        self.send("quit")
        self.p.wait(timeout=5)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("engine")
    ap.add_argument("--games", type=int, default=10)
    ap.add_argument("--movetime", type=int, default=30)
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()
    rng = random.Random(args.seed)
    eng = Engine(args.engine)
    results = {}
    for g in range(args.games):
        moves = []
        outcome = "200-ply cap"
        for ply in range(200):
            legal = eng.legal_moves(moves)
            if not legal:
                outcome = "no legal moves"
                break
            mv = rng.choice(legal) if ply < 6 else eng.best(moves, args.movetime)
            if mv not in legal:
                print(f"ILLEGAL move {mv} in game {g}: {' '.join(moves)}")
                sys.exit(1)
            moves.append(mv)
        results[outcome] = results.get(outcome, 0) + 1
        print(f"game {g + 1}: {len(moves)} plies, {outcome}")
    eng.quit()
    print("OK", results)


if __name__ == "__main__":
    main()
