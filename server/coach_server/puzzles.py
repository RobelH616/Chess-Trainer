"""Puzzle queue: every stored mistake becomes a puzzle from its original
position. Due cards come first; an attempt is graded (alternative moves that
are as good as the engine's choice count) and fed back into FSRS."""
import json
import threading

from . import _coach, srs
from .db import Database

ALT_TOLERANCE_WP = 0.03  # an alternative within 3% win probability of the best move is accepted


class PuzzleService:
    def __init__(self, db: Database, check_depth: int = 9):
        self.db = db
        self.check_depth = check_depth
        self.analyzer = _coach.Analyzer(16)
        self.lock = threading.Lock()

    def _puzzle(self, row: dict) -> dict:
        detail = json.loads(row["motifs"]) if row["motifs"] else {}
        return {
            "mistake_id": row["mistake_id"],
            "game_id": row["game_id"],
            "ply": row["ply"],
            "fen": row["fen_before"],
            "turn": row["fen_before"].split()[1],
            "class": row["class"],
            "phase": row["phase"],
            "your_move": row["played"],
            "your_move_san": row["played_san"],
            "motifs": [m["tag"] for m in detail.get("motifs", [])],
            "due": row["due"],
            "reps": row["reps"],
            "lapses": row["lapses"],
            "played_at": row["played_at"],
        }

    _SELECT = ("SELECT c.*, k.motifs, mv.game_id, mv.ply, mv.fen_before, mv.played, mv.played_san, mv.best,"
               " mv.best_san, mv.cp_before, mv.class, mv.phase, g.played_at"
               " FROM cards c JOIN mistakes k ON k.id = c.mistake_id JOIN moves mv ON mv.id = k.move_id"
               " JOIN games g ON g.id = mv.game_id")

    def next(self, now=None) -> dict | None:
        now_s = srs.iso(now or srs.utcnow())
        row = self.db.one(self._SELECT + " WHERE c.due <= ? ORDER BY c.due LIMIT 1", (now_s,))
        return self._puzzle(row) if row else None

    def get(self, mistake_id: int) -> dict:
        row = self.db.one(self._SELECT + " WHERE c.mistake_id = ?", (mistake_id,))
        if not row:
            raise KeyError(mistake_id)
        return self._puzzle(row)

    def stats(self, now=None) -> dict:
        now_s = srs.iso(now or srs.utcnow())
        due = self.db.one("SELECT count(*) AS n FROM cards WHERE due <= ?", (now_s,))["n"]
        total = self.db.one("SELECT count(*) AS n FROM cards")["n"]
        today = self.db.one("SELECT count(*) AS n, coalesce(sum(correct), 0) AS ok FROM attempts"
                            " WHERE at >= date('now')")
        nxt = self.db.one("SELECT min(due) AS d FROM cards WHERE due > ?", (now_s,))["d"]
        return {"due": due, "total": total, "reviewed_today": today["n"], "correct_today": today["ok"],
                "next_due": nxt}

    def _is_good_enough(self, fen: str, uci: str, best: str, cp_best: int) -> tuple[bool, int | None]:
        if uci == best:
            return True, cp_best
        with self.lock:
            r = self.analyzer.analyse(fen, [uci], depth=self.check_depth)
        line = r["lines"][0] if r["lines"] else None
        if line is None:  # the move ends the game
            b = _coach.Board(fen)
            b.push_uci(uci)
            return b.status() == "checkmate", None
        cp_after = 10000 - abs(line["mate"]) if line["mate"] is not None and line["mate"] < 0 else (
            -10000 + abs(line["mate"]) if line["mate"] is not None else -line["cp"])
        ok = _coach.win_probability(cp_after) >= _coach.win_probability(cp_best) - ALT_TOLERANCE_WP
        return ok, cp_after

    def attempt(self, mistake_id: int, uci: str, time_ms: int | None = None, now=None) -> dict:
        row = self.db.one(self._SELECT + " WHERE c.mistake_id = ?", (mistake_id,))
        if not row:
            raise KeyError(mistake_id)
        board = _coach.Board(row["fen_before"])
        if uci not in board.legal_moves():
            raise ValueError(f"illegal move {uci}")
        correct, _ = self._is_good_enough(row["fen_before"], uci, row["best"], row["cp_before"])
        if uci == row["played"]:
            correct = False  # repeating the original mistake is never right
        new = srs.review(row, correct, time_ms, now)
        with self.db.tx() as c:
            c.execute("UPDATE cards SET due=:due, stability=:stability, difficulty=:difficulty, reps=:reps,"
                      " lapses=:lapses, state=:state, last_review=:last_review, card_json=:card_json"
                      " WHERE mistake_id=:mistake_id", new)
            c.execute("INSERT INTO attempts(mistake_id, correct, time_ms) VALUES (?, ?, ?)",
                      (mistake_id, int(correct), time_ms))
        detail = json.loads(row["motifs"]) if row["motifs"] else {}
        return {"correct": correct, "your_attempt": uci, "your_attempt_san": board.san(uci),
                "best": row["best"], "best_san": row["best_san"],
                "best_line": detail.get("best_line", []), "best_line_san": detail.get("best_line_san", []),
                "original_mistake_san": row["played_san"], "refutation_san": detail.get("refutation_san", []),
                "next_due": new["due"], "motifs": detail.get("motifs", [])}
