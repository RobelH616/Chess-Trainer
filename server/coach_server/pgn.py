"""PGN reading and writing, built on libcoach's SAN support (no GPL deps)."""
import re
from dataclasses import dataclass, field

from . import _coach

STR_ORDER = ["Event", "Site", "Date", "Round", "White", "Black", "Result"]


@dataclass
class PgnGame:
    headers: dict[str, str] = field(default_factory=dict)
    start_fen: str = _coach.START_FEN
    moves_uci: list[str] = field(default_factory=list)
    moves_san: list[str] = field(default_factory=list)

    @property
    def result(self) -> str:
        return self.headers.get("Result", "*")


def write_pgn(headers: dict[str, str], start_fen: str, moves_uci: list[str]) -> str:
    board = _coach.Board(start_fen)
    hdr = dict(headers)
    if start_fen != _coach.START_FEN:
        hdr["SetUp"] = "1"
        hdr["FEN"] = start_fen
    keys = [k for k in STR_ORDER if k in hdr] + [k for k in hdr if k not in STR_ORDER]
    out = [f'[{k} "{hdr[k]}"]' for k in keys]
    tokens = []
    for u in moves_uci:
        white = board.turn() == "w"
        fullmove = int(board.fen().split()[5])
        if white:
            tokens.append(f"{fullmove}.")
        elif not tokens:
            tokens.append(f"{fullmove}...")
        tokens.append(board.push_uci(u))
    tokens.append(hdr.get("Result", "*"))
    # Wrap movetext at ~80 columns.
    lines, cur = [], ""
    for t in tokens:
        if cur and len(cur) + 1 + len(t) > 80:
            lines.append(cur)
            cur = t
        else:
            cur = f"{cur} {t}" if cur else t
    lines.append(cur)
    return "\n".join(out) + "\n\n" + "\n".join(lines) + "\n"


_HEADER = re.compile(r'^\[(\w+)\s+"((?:[^"\\]|\\.)*)"\]\s*$')
_RESULT = {"1-0", "0-1", "1/2-1/2", "*"}


def _strip_movetext(text: str) -> str:
    text = re.sub(r"\{[^}]*\}", " ", text)           # {comments}
    text = re.sub(r";[^\n]*", " ", text)             # ; line comments
    # (variations), possibly nested
    while True:
        new = re.sub(r"\([^()]*\)", " ", text)
        if new == text:
            break
        text = new
    text = re.sub(r"\$\d+", " ", text)               # NAGs
    text = re.sub(r"\d+\.(\.\.)?", " ", text)        # move numbers: 12. / 12...
    return text


def parse_pgn(text: str) -> list[PgnGame]:
    """Parse one or more games. Raises ValueError on an illegal move."""
    games: list[PgnGame] = []
    headers: dict[str, str] = {}
    movetext: list[str] = []

    def flush():
        if not headers and not "".join(movetext).strip():
            return
        g = PgnGame(headers=dict(headers))
        g.start_fen = headers.get("FEN", _coach.START_FEN)
        board = _coach.Board(g.start_fen)
        for tok in _strip_movetext(" ".join(movetext)).split():
            if tok in _RESULT:
                g.headers.setdefault("Result", tok)
                continue
            san = tok
            g.moves_uci.append(board.push_san(san))
            g.moves_san.append(san)
        games.append(g)

    in_moves = False
    for raw in text.splitlines():
        line = raw.strip()
        m = _HEADER.match(line)
        if m:
            if in_moves:
                flush()
                headers, movetext, in_moves = {}, [], False
            headers[m.group(1)] = m.group(2).replace('\\"', '"')
        elif line:
            in_moves = True
            movetext.append(line)
    flush()
    return games
