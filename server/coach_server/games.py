"""Game lifecycle: create, apply moves (validated by libcoach), finish, PGN."""
import datetime as dt
import random

from . import _coach
from .db import Database
from .pgn import write_pgn

RESULT_FOR_STATUS = {"stalemate": "1/2-1/2", "fifty_move": "1/2-1/2", "threefold": "1/2-1/2",
                     "insufficient": "1/2-1/2"}


class GameError(ValueError):
    pass


class GameService:
    def __init__(self, db: Database, on_finished=None):
        self.db = db
        self.on_finished = on_finished  # callback(game_id) — the post-game pipeline hooks in here

    # -- helpers
    def board(self, game: dict) -> _coach.Board:
        b = _coach.Board(game["start_fen"])
        for u in game["moves_uci"].split():
            b.push_uci(u)
        return b

    def get(self, game_id: int) -> dict:
        g = self.db.one("SELECT * FROM games WHERE id = ?", (game_id,))
        if not g:
            raise GameError(f"no game {game_id}")
        return g

    def state(self, game_id: int) -> dict:
        """Everything the UI needs to render a game."""
        g = self.get(game_id)
        b = _coach.Board(g["start_fen"])
        sans = [b.push_uci(u) for u in g["moves_uci"].split()]
        human = g["colour"][0]  # 'w' | 'b'
        return {
            "id": g["id"],
            "colour": g["colour"],
            "start_fen": g["start_fen"],
            "fen": b.fen(),
            "moves": g["moves_uci"].split(),
            "sans": sans,
            "turn": b.turn(),
            "human_to_move": g["status"] == "playing" and b.turn() == human,
            "check": b.is_check(),
            "status": g["status"],
            "result": g["result"],
            "termination": g["termination"],
            "legal": b.legal_moves() if g["status"] == "playing" else [],
            "movetime_ms": g["engine_movetime"],
            "pgn": g["pgn"],
            "analysed": bool(g["analysed"]),
            "steer": bool(g["steer"]),
        }

    # -- lifecycle
    def create(self, colour: str = "white", movetime_ms: int = 1000, start_fen: str = _coach.START_FEN,
               steer: bool = True) -> int:
        if colour == "random":
            colour = random.choice(["white", "black"])
        if colour not in ("white", "black"):
            raise GameError("colour must be white, black or random")
        try:
            _coach.Board(start_fen)
        except ValueError as e:
            raise GameError(str(e)) from e
        return self.db.execute(
            "INSERT INTO games(colour, start_fen, engine_movetime, steer) VALUES (?, ?, ?, ?)",
            (colour, start_fen, max(50, min(movetime_ms, 30000)), int(steer)))

    def push(self, game_id: int, uci: str, by_engine: bool = False) -> dict:
        """Apply a move. Raises GameError if it is illegal or not that side's turn."""
        g = self.get(game_id)
        if g["status"] != "playing":
            raise GameError("game is over")
        b = self.board(g)
        human_turn = b.turn() == g["colour"][0]
        if human_turn == by_engine:
            raise GameError("not your turn" if not by_engine else "not the engine's turn")
        if uci not in b.legal_moves():
            raise GameError(f"illegal move {uci}")
        b.push_uci(uci)
        moves = (g["moves_uci"] + " " + uci).strip()
        self.db.execute("UPDATE games SET moves_uci = ? WHERE id = ?", (moves, game_id))
        status = b.status()
        if status != "ongoing":
            if status == "checkmate":
                result = "0-1" if b.turn() == "w" else "1-0"
            else:
                result = RESULT_FOR_STATUS[status]
            self.finish(game_id, result, status)
        return self.state(game_id)

    def resign(self, game_id: int) -> dict:
        g = self.get(game_id)
        if g["status"] != "playing":
            raise GameError("game is over")
        self.finish(game_id, "0-1" if g["colour"] == "white" else "1-0", "resignation")
        return self.state(game_id)

    def finish(self, game_id: int, result: str, termination: str) -> None:
        g = self.get(game_id)
        human, engine = "You", "ChessCoach"
        headers = {
            "Event": "Coach game",
            "Site": "chess-coach",
            "Date": dt.date.today().strftime("%Y.%m.%d"),
            "Round": "-",
            "White": human if g["colour"] == "white" else engine,
            "Black": engine if g["colour"] == "white" else human,
            "Result": result,
            "Termination": termination,
        }
        pgn = write_pgn(headers, g["start_fen"], g["moves_uci"].split())
        self.db.execute(
            "UPDATE games SET status = 'finished', result = ?, termination = ?, pgn = ? WHERE id = ?",
            (result, termination, pgn, game_id))
        if self.on_finished:
            self.on_finished(game_id)

    def list(self, limit: int = 50) -> list[dict]:
        return self.db.query(
            "SELECT id, played_at, colour, result, status, termination, opening_eco, opening_name, source, analysed,"
            " (length(moves_uci) - length(replace(moves_uci, ' ', '')) + (moves_uci != '')) AS plies"
            " FROM games ORDER BY id DESC LIMIT ?", (limit,))
