"""Generate demo games for screenshots: a weak, noisy "Me" against the engine.

    python tools/demo_games.py --games 8 --out demo.pgn [--post http://127.0.0.1:8000]
"""
import argparse
import json
import random
import sys
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "server"))
from coach_server import _coach  # noqa: E402
from coach_server.pgn import write_pgn  # noqa: E402


def play(rng: random.Random, me_white: bool, an: _coach.Analyzer) -> tuple[list[str], str]:
    b = _coach.Board()
    while b.status() == "ongoing" and b.ply() < 160:
        mine = (b.turn() == "w") == me_white
        if mine:
            r = an.analyse(b.fen(), [], depth=rng.choice([1, 2, 3]), multipv=4)
            lines = r["lines"]
            # Usually a decent move, sometimes a careless one.
            mv = rng.choice(lines)["pv"][0] if rng.random() < 0.35 else lines[0]["pv"][0]
        else:
            mv = an.analyse(b.fen(), [], nodes=20000)["best"]
        b.push_uci(mv)
    status = b.status()
    if status == "checkmate":
        result = "0-1" if b.turn() == "w" else "1-0"
    elif status == "ongoing":
        result = "*"
    else:
        result = "1/2-1/2"
    return b.moves(), result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", type=int, default=8)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--out", default="demo.pgn")
    ap.add_argument("--post", help="backend URL to import into")
    a = ap.parse_args()
    rng = random.Random(a.seed)
    an = _coach.Analyzer(16)
    chunks = []
    for i in range(a.games):
        me_white = i % 2 == 0
        moves, result = play(rng, me_white, an)
        hdr = {"Event": "Demo", "White": "Me" if me_white else "Engine", "Black": "Engine" if me_white else "Me",
               "Result": result}
        chunks.append(write_pgn(hdr, _coach.START_FEN, moves))
        print(f"game {i + 1}: {len(moves)} plies {result}")
    text = "\n".join(chunks)
    Path(a.out).write_text(text)
    if a.post:
        req = urllib.request.Request(a.post + "/api/import", data=json.dumps({"pgn": text, "player": "Me"}).encode(),
                                     headers={"Content-Type": "application/json"})
        print(urllib.request.urlopen(req).read().decode())


if __name__ == "__main__":
    main()
