"""Weakness profile: miss rates per motif, opening and game phase, each with a
95% Wilson interval so a handful of samples is visibly uncertain."""
import json
import math
from collections import Counter

from .db import Database

MIN_SAMPLES_FOR_TREND = 5


def wilson(k: int, n: int, z: float = 1.96) -> tuple[float, float]:
    if n == 0:
        return 0.0, 1.0
    p = k / n
    denom = 1 + z * z / n
    centre = (p + z * z / (2 * n)) / denom
    half = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / denom
    return max(0.0, centre - half), min(1.0, centre + half)


def rate(k: int, n: int) -> dict:
    lo, hi = wilson(k, n)
    return {"k": k, "n": n, "rate": (k / n) if n else None, "lo": lo, "hi": hi,
            "reliable": n >= MIN_SAMPLES_FOR_TREND}


class ProfileService:
    def __init__(self, db: Database):
        self.db = db

    def motifs(self) -> list[dict]:
        """How often you miss each kind of tactic when it is there."""
        rows = self.db.query(
            "SELECT o.motif, count(*) AS n, sum(1 - o.taken) AS missed FROM opportunities o"
            " JOIN moves m ON m.id = o.move_id WHERE m.by_human = 1 GROUP BY o.motif")
        out = [{"motif": r["motif"], **rate(r["missed"], r["n"])} for r in rows]
        return sorted(out, key=lambda r: -(r["rate"] or 0))

    def mistake_tags(self) -> list[dict]:
        """Why your mistakes happened (motif tags on mistakes)."""
        c = Counter()
        for r in self.db.query("SELECT motifs FROM mistakes"):
            for m in json.loads(r["motifs"]).get("motifs", []):
                c[m["tag"]] += 1
        return [{"tag": t, "count": n} for t, n in c.most_common()]

    def _grouped(self, key_sql: str, extra_where: str = "") -> list[dict]:
        rows = self.db.query(
            f"SELECT {key_sql} AS key, count(*) AS n,"
            " sum(CASE WHEN m.class IN ('mistake','blunder') THEN 1 ELSE 0 END) AS errors,"
            " avg(max(0, m.wp_before - m.wp_after)) AS avg_wp_loss, count(DISTINCT m.game_id) AS games"
            " FROM moves m JOIN games g ON g.id = m.game_id"
            f" WHERE m.by_human = 1 {extra_where} GROUP BY key")
        out = []
        for r in rows:
            out.append({"key": r["key"], "games": r["games"], "avg_wp_loss": r["avg_wp_loss"],
                        **rate(r["errors"], r["n"])})
        return sorted(out, key=lambda r: -(r["rate"] or 0))

    def phases(self) -> list[dict]:
        return self._grouped("m.phase")

    def openings(self) -> list[dict]:
        # Opening quality = errors in the first 12 moves of games with that opening.
        return self._grouped("coalesce(g.opening_eco || ' ' || g.opening_name, 'Unclassified')", "AND m.ply < 24")

    def timeline(self) -> list[dict]:
        """Per analysed game, chronological: accuracy proxy and error rate."""
        rows = self.db.query(
            "SELECT g.id, g.played_at, count(*) AS n,"
            " sum(CASE WHEN m.class IN ('mistake','blunder') THEN 1 ELSE 0 END) AS errors,"
            " sum(CASE WHEN m.class = 'blunder' THEN 1 ELSE 0 END) AS blunders,"
            " avg(max(0, m.wp_before - m.wp_after)) AS avg_wp_loss"
            " FROM games g JOIN moves m ON m.game_id = g.id WHERE m.by_human = 1 AND g.analysed = 1"
            " GROUP BY g.id ORDER BY g.played_at, g.id")
        return [{"game_id": r["id"], "played_at": r["played_at"], "moves": r["n"], "errors": r["errors"],
                 "blunders": r["blunders"], "error_rate": r["errors"] / r["n"],
                 "accuracy": max(0.0, 100 * (1 - 4 * (r["avg_wp_loss"] or 0)))} for r in rows]

    def puzzles(self) -> dict:
        r = self.db.one("SELECT count(*) AS n, coalesce(sum(correct), 0) AS ok FROM attempts")
        daily = self.db.query("SELECT date(at) AS day, count(*) AS n, sum(correct) AS ok FROM attempts"
                              " GROUP BY day ORDER BY day")
        return {"overall": rate(r["ok"], r["n"]), "daily": daily}

    def summary(self) -> dict:
        games = self.db.one("SELECT count(*) AS n FROM games WHERE analysed = 1")["n"]
        return {"games_analysed": games, "motifs": self.motifs(), "mistake_tags": self.mistake_tags(),
                "phases": self.phases(), "openings": self.openings(), "timeline": self.timeline(),
                "puzzles": self.puzzles()}
