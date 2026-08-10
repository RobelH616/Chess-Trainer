import pytest

from coach_server import _coach
from coach_server.pgn import parse_pgn, write_pgn

SAMPLE = """[Event "Casual"]
[White "A"]
[Black "B"]
[Result "1-0"]

1. e4 e5 2. Nf3 {a comment} Nc6 3. Bc4 (3. Bb5 a6) 3... Nd4?! $6 4. Nxe5 Qg5
5. Nxf7 Qxg2 6. Rf1 Qxe4+ 7. Be2 Nf3# 0-1

[Event "Second"]
[Result "*"]

1. d4 d5 *
"""


def test_parse_multiple_games_with_comments_variations_nags():
    games = parse_pgn(SAMPLE)
    assert len(games) == 2
    g = games[0]
    assert g.headers["White"] == "A"
    assert g.moves_uci[:4] == ["e2e4", "e7e5", "g1f3", "b8c6"]
    assert g.moves_uci[-1] == "d4f3"
    b = _coach.Board()
    for u in g.moves_uci:
        b.push_uci(u)
    assert b.status() == "checkmate"
    assert games[1].moves_uci == ["d2d4", "d7d5"]


def test_round_trip():
    moves = ["e2e4", "c7c5", "g1f3", "d7d6", "d2d4", "c5d4", "f3d4", "g8f6", "b1c3", "a7a6"]
    text = write_pgn({"Event": "t", "Result": "*"}, _coach.START_FEN, moves)
    assert "1. e4 c5 2. Nf3 d6 3. d4 cxd4 4. Nxd4 Nf6 5. Nc3 a6 *" in text
    assert parse_pgn(text)[0].moves_uci == moves


def test_custom_start_fen_round_trip():
    fen = "4k3/8/8/8/8/8/4P3/4K3 b - - 0 1"
    text = write_pgn({"Result": "*"}, fen, ["e8d7", "e2e4"])
    assert '[FEN "4k3/8/8/8/8/8/4P3/4K3 b - - 0 1"]' in text
    assert "1... Kd7 2. e4" in text
    g = parse_pgn(text)[0]
    assert g.start_fen == fen and g.moves_uci == ["e8d7", "e2e4"]


def test_illegal_move_raises():
    with pytest.raises(ValueError):
        parse_pgn("1. e4 e5 2. Ke3 *")
