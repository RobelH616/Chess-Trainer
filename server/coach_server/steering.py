"""Steering games towards the player's weaknesses.

Opening steering (milestone 6): a tree of positions from past games. Among
engine moves within a margin of the best, prefer the one from which past
games led to positions where the player erred, weighted by how overdue that
puzzle card is (FSRS retrievability) and discounted by distance.

Middlegame steering (milestone 7): due mistakes' feature vectors are handed to
the engine (UCI options CoachTargets/SteerMargin); its root search plays the
in-margin move whose principal line ends most similar to them."""
import json
import threading
from collections import defaultdict

from . import _coach, srs
from .db import Database
from .openings import position_key

OPENING_PLIES = 24
SEARCH_PLIES = 14
DISCOUNT = 0.85


def target_weight(card: dict, now=None) -> float:
    """Higher for cards that are due and more forgotten."""
    r = srs.retrievability(card, now)
    due = card["due"] <= srs.iso(now or srs.utcnow())
    return (1.0 - r) + (0.5 if due else 0.0) + 0.1


class SteeringService:
    def __init__(self, db: Database, margin_cp: int = 30, depth: int = 8):
        self.db = db
        self.margin_cp = margin_cp
        self.depth = depth
        self.analyzer = _coach.Analyzer(16)
        self.lock = threading.Lock()
        self._tree = None  # (children, targets)

    def invalidate(self, *_):
        self._tree = None

    # ------------------------------------------------------------ the tree
    def tree(self):
        if self._tree is not None:
            return self._tree
        children: dict[str, dict[str, str]] = defaultdict(dict)  # key -> {uci: child key}
        rows = self.db.query("SELECT game_id, fen_before, played FROM moves WHERE ply < ? ORDER BY game_id, ply",
                             (OPENING_PLIES + SEARCH_PLIES,))
        for r in rows:
            b = _coach.Board(r["fen_before"])
            b.push_uci(r["played"])
            children[position_key(r["fen_before"])][r["played"]] = position_key(b.fen())
        targets: dict[str, float] = defaultdict(float)
        for c in self.db.query("SELECT c.*, mv.fen_before FROM cards c JOIN mistakes k ON k.id = c.mistake_id"
                               " JOIN moves mv ON mv.id = k.move_id"):
            targets[position_key(c["fen_before"])] += target_weight(c)
        self._tree = (dict(children), dict(targets))
        return self._tree

    def value(self, key: str) -> float:
        """Discounted, overdue-weighted mass of mistake positions reachable from `key`."""
        children, targets = self.tree()
        total, frontier, seen = 0.0, [key], {key}
        for dist in range(SEARCH_PLIES + 1):
            nxt = []
            for k in frontier:
                total += targets.get(k, 0.0) * DISCOUNT ** dist
                for child in children.get(k, {}).values():
                    if child not in seen:
                        seen.add(child)
                        nxt.append(child)
            frontier = nxt
            if not frontier:
                break
        return total

    # ------------------------------------------------------------ opening choice
    def opening_move(self, start_fen: str, moves: list[str]) -> dict | None:
        """Return {uci, value, cp, best_cp} for a steered move, or None to let the engine choose."""
        if len(moves) >= OPENING_PLIES:
            return None
        board = _coach.Board(start_fen)
        for u in moves:
            board.push_uci(u)
        children, targets = self.tree()
        if not targets or position_key(board.fen()) not in children:
            return None  # off the map of past games
        with self.lock:
            r = self.analyzer.analyse(board.fen(), [], depth=self.depth, multipv=5)
        lines = [l for l in r["lines"] if l["cp"] is not None]
        if not lines:
            return None
        best_cp = lines[0]["cp"]
        best = None
        for l in lines:
            if l["cp"] < best_cp - self.margin_cp:
                continue
            b = _coach.Board(board.fen())
            b.push_uci(l["pv"][0])
            v = self.value(position_key(b.fen()))
            if v > 0 and (best is None or v > best["value"]):
                best = {"uci": l["pv"][0], "value": v, "cp": l["cp"], "best_cp": best_cp}
        return best

    # ------------------------------------------------------------ middlegame targets
    def coach_targets(self, limit: int = 40) -> str:
        """UCI CoachTargets value: comma-separated hexfeatures:weight for the most overdue mistakes."""
        rows = self.db.query("SELECT c.*, k.features FROM cards c JOIN mistakes k ON k.id = c.mistake_id"
                             " WHERE k.features IS NOT NULL")
        scored = sorted(((target_weight(c), c["features"]) for c in rows), key=lambda x: -x[0])[:limit]
        return ",".join(f"{bytes(f).hex()}:{w:.3f}" for w, f in scored)
