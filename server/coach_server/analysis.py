"""Post-game pipeline: analyse a finished game, store per-move judgements,
mistakes (with motif tags and similarity features) and tactical
opportunities, and create a puzzle card for every mistake."""
import json
import logging
import threading
from concurrent.futures import Future, ThreadPoolExecutor

from . import _coach, openings, srs
from .db import Database
from .pgn import parse_pgn

log = logging.getLogger("coach.analysis")

MISTAKE_CLASSES = ("inaccuracy", "mistake", "blunder")
PUZZLE_CLASSES = ("mistake", "blunder")  # inaccuracies rarely have one clear answer
OPENING_ERROR_MAX_FULLMOVE = 12


class AnalysisService:
    def __init__(self, db: Database, depth: int = 10, hash_mb: int = 64):
        self.db = db
        self.depth = depth
        self.analyzer = _coach.GameAnalyzer(hash_mb)
        self.lock = threading.Lock()  # one analysis at a time (the analyzer is not re-entrant)
        self.pool = ThreadPoolExecutor(max_workers=1, thread_name_prefix="analysis")
        self.listeners: list = []  # callables(game_id) notified when a game's analysis is stored

    def submit(self, game_id: int) -> Future:
        return self.pool.submit(self._safe_analyse, game_id)

    def _safe_analyse(self, game_id: int) -> None:
        try:
            self.analyse_game(game_id)
        except Exception:
            log.exception("analysis of game %s failed", game_id)

    # ------------------------------------------------------------ repertoire
    def _repertoire_moves(self, position_key: str, exclude_game: int) -> set[str]:
        """Moves the player has played (without erring) from this position in other games."""
        rows = self.db.query(
            "SELECT m.fen_before, m.played FROM moves m WHERE m.by_human = 1 AND m.game_id != ?"
            " AND m.class = 'ok' AND m.ply < ?", (exclude_game, 2 * OPENING_ERROR_MAX_FULLMOVE))
        return {r["played"] for r in rows if openings.position_key(r["fen_before"]) == position_key}

    # ------------------------------------------------------------ main entry
    def analyse_game(self, game_id: int) -> list[dict]:
        g = self.db.one("SELECT * FROM games WHERE id = ?", (game_id,))
        if not g:
            raise ValueError(f"no game {game_id}")
        moves = g["moves_uci"].split()
        human = g["colour"][0]
        with self.lock:
            res = self.analyzer.analyse(g["start_fen"], moves, depth=self.depth)
        eco, name = openings.classify(g["start_fen"], moves)

        with self.db.tx() as c:
            c.execute("DELETE FROM moves WHERE game_id = ?", (game_id,))  # cascades to mistakes/opps/cards
            for m in res:
                by_human = m["mover"] == human
                motifs = list(m["motifs"])
                fullmove = int(m["fen_before"].split()[5])
                if (by_human and m["class"] in MISTAKE_CLASSES and fullmove <= OPENING_ERROR_MAX_FULLMOVE):
                    rep = self._repertoire_moves(openings.position_key(m["fen_before"]), game_id)
                    if rep and m["played"] not in rep:
                        motifs.append({"tag": "opening_error", "squares": [m["played"][:2], m["played"][2:4]]})
                cur = c.execute(
                    "INSERT INTO moves(game_id, ply, fen_before, played, played_san, best, best_san, cp_before,"
                    " cp_after, wp_before, wp_after, class, by_human, phase) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                    (game_id, m["ply"], m["fen_before"], m["played"], m["played_san"], m["best"], m["best_san"],
                     m["cp_before"], m["cp_after"], m["wp_before"], m["wp_after"], m["class"], int(by_human),
                     m["phase"]))
                move_id = cur.lastrowid
                if not by_human:
                    continue
                for o in m["opportunities"]:
                    c.execute("INSERT INTO opportunities(move_id, motif, taken) VALUES (?,?,?)",
                              (move_id, o["motif"], int(o["taken"])))
                if m["class"] in MISTAKE_CLASSES:
                    tags = [x["tag"] for x in motifs]
                    feats = _coach.features(m["fen_before"], human, tags)
                    detail = {"motifs": motifs, "best_line": m["best_line"], "best_line_san": m["best_line_san"],
                              "refutation": m["refutation"], "refutation_san": m["refutation_san"]}
                    mid = c.execute("INSERT INTO mistakes(move_id, motifs, features) VALUES (?,?,?)",
                                    (move_id, json.dumps(detail), feats)).lastrowid
                    if m["class"] not in PUZZLE_CLASSES:
                        continue
                    row = srs.new_card_row(mid)
                    c.execute("INSERT INTO cards(mistake_id, due, stability, difficulty, reps, lapses, state,"
                              " last_review, card_json) VALUES (:mistake_id, :due, :stability, :difficulty, :reps,"
                              " :lapses, :state, :last_review, :card_json)", row)
            c.execute("UPDATE games SET analysed = 1, opening_eco = ?, opening_name = ? WHERE id = ?",
                      (eco, name, game_id))
        for fn in self.listeners:
            fn(game_id)
        return res

    # ------------------------------------------------------------ PGN import
    def import_pgn(self, text: str, player: str | None = None) -> list[int]:
        """Store games from PGN text (not analysed yet). The player's colour is
        taken from the White/Black headers matching `player`, else White."""
        ids = []
        for g in parse_pgn(text):
            colour = "white"
            if player and g.headers.get("Black", "").lower() == player.lower():
                colour = "black"
            from .pgn import write_pgn
            pgn = write_pgn(g.headers, g.start_fen, g.moves_uci)
            gid = self.db.execute(
                "INSERT INTO games(pgn, colour, result, start_fen, moves_uci, status, termination, source)"
                " VALUES (?, ?, ?, ?, ?, 'finished', ?, 'import')",
                (pgn, colour, g.result, g.start_fen, " ".join(g.moves_uci), g.headers.get("Termination")))
            ids.append(gid)
        return ids

    def analyse_pgn(self, text: str, player: str | None = None) -> list[int]:
        """The spec's analyse_game(pgn): import, then analyse synchronously."""
        ids = self.import_pgn(text, player)
        for gid in ids:
            self.analyse_game(gid)
        return ids

    # ------------------------------------------------------------ read model
    def game_analysis(self, game_id: int) -> list[dict]:
        rows = self.db.query(
            "SELECT m.*, k.id AS mistake_id, k.motifs AS mistake_detail FROM moves m"
            " LEFT JOIN mistakes k ON k.move_id = m.id WHERE m.game_id = ? ORDER BY m.ply", (game_id,))
        opps = self.db.query(
            "SELECT o.move_id, o.motif, o.taken FROM opportunities o JOIN moves m ON m.id = o.move_id"
            " WHERE m.game_id = ?", (game_id,))
        by_move: dict[int, list] = {}
        for o in opps:
            by_move.setdefault(o["move_id"], []).append({"motif": o["motif"], "taken": bool(o["taken"])})
        out = []
        for r in rows:
            detail = json.loads(r.pop("mistake_detail")) if r.get("mistake_id") else None
            r["by_human"] = bool(r["by_human"])
            r["detail"] = detail
            r["opportunities"] = by_move.get(r["id"], [])
            out.append(r)
        return out
