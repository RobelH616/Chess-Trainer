"""ECO opening classification from the Lichess chess-openings dataset (CC0).

Each named line is replayed once to build position → (eco, name); a game is
classified by the deepest position it reaches that has a name. Keyed by
position (not move order), so transpositions classify correctly."""
import csv
from functools import lru_cache
from pathlib import Path

from . import _coach
from .pgn import _strip_movetext

DATA = Path(__file__).parent / "data" / "openings"


def position_key(fen: str) -> str:
    return " ".join(fen.split()[:4])  # placement, side, castling, ep


@lru_cache(maxsize=1)
def _table() -> dict[str, tuple[str, str]]:
    table: dict[str, tuple[str, str]] = {}
    for f in sorted(DATA.glob("*.tsv")):
        with f.open(encoding="utf-8") as fh:
            for row in csv.DictReader(fh, delimiter="\t"):
                b = _coach.Board()
                try:
                    for san in _strip_movetext(row["pgn"]).split():
                        b.push_san(san)
                except ValueError:
                    continue
                table[position_key(b.fen())] = (row["eco"], row["name"])
    return table


def classify(start_fen: str, moves_uci: list[str]) -> tuple[str | None, str | None]:
    if start_fen != _coach.START_FEN:
        return None, None
    table = _table()
    b = _coach.Board()
    found: tuple[str | None, str | None] = (None, None)
    for u in moves_uci[:40]:
        b.push_uci(u)
        hit = table.get(position_key(b.fen()))
        if hit:
            found = hit
    return found
