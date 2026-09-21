# Chess Coach

A chess engine that coaches you from **your own mistakes**. Play it in the
browser; after each game it finds where you went wrong, explains *why* (missed
fork, hanging piece, allowed mate…), turns every mistake into a spaced-repetition
puzzle, tracks your weaknesses with honest confidence intervals, and then
**steers future games towards the positions you get wrong**, without ever
playing worse than a fixed margin from its best move.

```
┌──────────────┐  WebSocket/HTTP  ┌──────────────────┐   UCI (stdin/stdout)   ┌────────────────────┐
│ TS web app   │ ◄──────────────► │ Python backend   │ ◄────────────────────► │ C++ engine (play)  │
│ board, review│                  │ FastAPI + SQLite │   nanobind module      │ libcoach (analysis,│
│ puzzles,stats│                  │ FSRS, profiles   │ ◄────────────────────► │ motifs, similarity)│
└──────────────┘                  └──────────────────┘                        └────────────────────┘
```

One C++ core library, `libcoach`, builds two ways: a **UCI executable** that plays
games (and works in Arena / Cute Chess), and a **Python module** (`_coach`, via
nanobind) the backend calls for analysis.

## What's in it

| Layer | Highlights |
|---|---|
| `engine/` (C++20) | Bitboards (12 × `uint64_t`), 16-bit moves, make/unmake with an undo stack, Zobrist hashing, **magic bitboards** (ray-loop originals kept as the test reference), perft. Negamax alpha-beta (PVS) with iterative deepening, quiescence + SEE pruning, TT, null move, LMR, killers/history, MultiPV. PeSTO tapered eval + mobility, pawn structure, king safety, bishop pair. |
| `libcoach` | Win-probability move classification, static exchange evaluation, motif detectors (fork, pin/skewer, discovered attack, hanging piece, back rank, mate, material), opportunity tracking (taken vs missed), position features + similarity search, root **steering**. |
| `server/` (Python) | FastAPI + SQLite (plain SQL), post-game analysis pipeline, py-fsrs puzzle scheduling, weakness profile with Wilson intervals, opening + middlegame steering, PGN reader/writer (no GPL dependencies), Lichess opening names (CC0). |
| `web/` (TypeScript) | Vite, cm-chessboard (MIT), chess.js (BSD-2), uPlot (MIT). Pages: Play (eval bar + live engine line), Review, Puzzles, Weaknesses, in a minimal dark black-and-white theme. |

### How a move is judged

1. Search the position before and after your move.
2. Convert each score to win probability: `wp = 1 / (1 + 10^(-cp/400))`. Losing
   200 cp from a level position matters far more than from +10, and this captures it.
3. Classify the win probability lost: inaccuracy > 10%, mistake > 20%, blunder > 30%.
4. Tag *why*: untaken opportunities become `missed_fork`, `missed_mate`…; the
   position after your move is checked for `hanging_piece`, `allowed_mate`,
   `back_rank`, and the opponent's best reply for `allowed_fork` / `allowed_pin`.
   Before move 12, leaving your own repertoire (moves you played without error in
   earlier games) adds `opening_error`.

Opportunities are recorded whether or not you took them, so the profile
reports **rates** ("you missed 7 of 10 forks, 95% CI 40–89%"), not just counts.

### Steering

* **Openings:** a tree of positions from your past games. Among engine moves
  within 30 cp of the best, pick the one from which your old games reached
  positions where you erred, weighted by how overdue that puzzle card is
  (FSRS retrievability) and discounted by distance.
* **Middlegames:** the backend sends the feature vectors of your most overdue
  mistakes to the engine (`setoption name CoachTargets`). At the root the
  engine uses MultiPV to find every move within `SteerMargin` of the best, plays
  each principal line out, and picks the line whose end position is most
  similar (weighted Jaccard of pawn/piece/king-zone bitboards + material +
  motif tags) to a target. It never plays a move worse than best − margin.

## Results so far

| Check | Result |
|---|---|
| Perft, 7 standard positions to full depth (626M nodes) | **37/37 exact**, 13.7 Mnps (legality via make/unmake) |
| Perft edge cases (ep pins, castling through check, promotions) | 14/14 |
| Win At Chess, 300 positions | **274/300 at 0.5 s/position** |
| Self-play stress test | no crashes / illegal moves |
| Unit tests | 36 Catch2 cases (engine + every motif detector), 24 pytest |

A rating estimate (games vs rated engines / a Lichess bot account) and
before/after charts of personal mistake rates come once there's enough play.

## Building

### Linux / macOS

```bash
python -m venv .venv && . .venv/bin/activate
pip install -r server/requirements.txt
cmake -S engine -B engine/build -DCMAKE_BUILD_TYPE=Release -DCOACH_PYTHON=ON -DPython_EXECUTABLE=$(which python)
cmake --build engine/build -j
(cd web && npm ci && npm run build)
(cd server && uvicorn coach_server.app:create_app --factory --port 8000)   # http://localhost:8000
```

### Windows (no Visual Studio needed)

The C++ toolchain is Zig's bundled clang, installed into the project venv:

```bash
uv venv .venv && uv pip install --python .venv/Scripts/python.exe cmake ninja ziglang -r server/requirements.txt
export PATH="$PWD/.venv/Scripts:$PATH"
cmake -S engine -B engine/build -G Ninja -DCMAKE_TOOLCHAIN_FILE=../cmake/zig-toolchain.cmake \
      -DCOACH_PYTHON=ON -DPython_EXECUTABLE=$PWD/.venv/Scripts/python.exe
cmake --build engine/build
(cd web && npm ci && npm run build)
```

Then double-click **`start.cmd`**: it starts the server on port 8000 and opens
http://127.0.0.1:8000. Games are stored in `data/dev.db` (not committed).

### Docker

```bash
docker build -t chess-coach . && docker run -p 8000:8000 -v coach-data:/data chess-coach
```

## Testing

```bash
engine/build/coach_tests                      # Catch2: perft (shallow), bitboards, search, SEE, motifs, features
engine/build/perft suite                      # full-depth perft with timing
engine/build/epd engine/tests/data/wac.epd 500   # Win At Chess
python tools/selfplay.py engine/build/coach_uci --games 10
(cd server && python -m pytest -q)
(cd web && npx playwright test)               # end-to-end: play → blunder → Review → Puzzles
tools/sprt.sh new_engine base_engine          # fastchess SPRT: is a change stronger?
```

Debug builds with `-DCOACH_SANITIZE=ON` run under AddressSanitizer + UBSan (in CI on Linux).

## UCI extras

| Command / option | Meaning |
|---|---|
| `setoption name MultiPV value N` | top-N lines |
| `setoption name SteerMargin value 30` | steering margin in centipawns (0 = off) |
| `setoption name CoachTargets value hex:w,…` | serialised mistake features + weights |
| `d`, `eval`, `go perft N` | board, evaluation breakdown, perft divide |

## Licences

No licence chosen yet for the project's own code. Dependencies were chosen to avoid GPL, so a permissive licence (e.g. MIT) stays open: cm-chessboard (MIT), chess.js
(BSD-2), uPlot (MIT), nanobind (BSD-3), Catch2 (BSL-1.0), py-fsrs (MIT), FastAPI (MIT);
python-chess and chessground (GPL-3) are deliberately not used. Piece images: the
"staunty" set shipped with cm-chessboard, licensed CC BY-NC-SA 4.0 (non-commercial; swap to
cm-chessboard's `standard.svg` in `web/src/board.ts` for commercial use). Opening names:
lichess-org/chess-openings (CC0). Evaluation tables: PeSTO (Ronald Friederich), as
published on the Chess Programming Wiki. WAC test positions from Reinfeld's
*Win At Chess* (EPD from fsmosca/chess-artist).
