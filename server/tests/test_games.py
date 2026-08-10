import pytest

from coach_server.games import GameError, GameService


def test_fools_mate_finishes_game(db):
    gs = GameService(db)
    gid = gs.create("black")  # human plays black; we drive both sides here
    for uci, by_engine in [("f2f3", True), ("e7e5", False), ("g2g4", True), ("d8h4", False)]:
        st = gs.push(gid, uci, by_engine=by_engine)
    assert st["status"] == "finished"
    assert st["result"] == "0-1"
    assert st["termination"] == "checkmate"
    assert "2. g4 Qh4# 0-1" in st["pgn"]


def test_rejects_illegal_and_out_of_turn(db):
    gs = GameService(db)
    gid = gs.create("white")
    with pytest.raises(GameError):
        gs.push(gid, "e2e5")
    with pytest.raises(GameError):
        gs.push(gid, "e2e4", by_engine=True)
    gs.push(gid, "e2e4")
    with pytest.raises(GameError):
        gs.push(gid, "e7e5")  # engine's turn, not the human's


def test_resign(db):
    gs = GameService(db)
    gid = gs.create("white")
    st = gs.resign(gid)
    assert st["result"] == "0-1" and st["termination"] == "resignation"


def test_finish_callback(db):
    seen = []
    gs = GameService(db, on_finished=seen.append)
    gid = gs.create("white")
    gs.resign(gid)
    assert seen == [gid]
