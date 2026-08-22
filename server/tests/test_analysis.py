import json

from coach_server.analysis import AnalysisService
from coach_server.games import GameService
from coach_server import openings, srs

FOOLS = """[White "Me"]
[Black "Them"]
[Result "0-1"]

1. f3 e5 2. g4 Qh4# 0-1
"""


def test_pipeline_stores_moves_mistakes_cards(db):
    an = AnalysisService(db, depth=6, hash_mb=8)
    [gid] = an.analyse_pgn(FOOLS, player="Me")
    moves = db.query("SELECT * FROM moves WHERE game_id = ? ORDER BY ply", (gid,))
    assert len(moves) == 4
    assert [m["by_human"] for m in moves] == [1, 0, 1, 0]
    assert moves[2]["class"] == "blunder" and moves[2]["played_san"] == "g4"
    mistakes = db.query("SELECT * FROM mistakes")
    assert len(mistakes) >= 1
    detail = json.loads(mistakes[-1]["motifs"])
    assert "allowed_mate" in [m["tag"] for m in detail["motifs"]]
    assert len(mistakes[-1]["features"]) == 79
    cards = db.query("SELECT * FROM cards")
    assert 1 <= len(cards) <= len(mistakes)  # cards only for mistakes/blunders
    g = db.one("SELECT * FROM games WHERE id = ?", (gid,))
    assert g["analysed"] == 1 and g["opening_eco"] is not None


def test_reanalysis_replaces_rows(db):
    an = AnalysisService(db, depth=4, hash_mb=8)
    [gid] = an.analyse_pgn(FOOLS, player="Me")
    n = db.one("SELECT count(*) AS n FROM moves")["n"]
    an.analyse_game(gid)
    assert db.one("SELECT count(*) AS n FROM moves")["n"] == n


def test_player_colour_from_headers(db):
    an = AnalysisService(db, depth=4, hash_mb=8)
    [gid] = an.import_pgn(FOOLS, player="Them")
    assert db.one("SELECT colour FROM games WHERE id = ?", (gid,))["colour"] == "black"


def test_finished_game_triggers_analysis(db):
    an = AnalysisService(db, depth=4, hash_mb=8)
    gs = GameService(db, on_finished=an.submit)
    gid = gs.create("white")
    for uci, eng in [("f2f3", False), ("e7e5", True), ("g2g4", False), ("d8h4", True)]:
        gs.push(gid, uci, by_engine=eng)
    an.pool.shutdown(wait=True)
    assert db.one("SELECT analysed FROM games WHERE id = ?", (gid,))["analysed"] == 1
    assert an.game_analysis(gid)[2]["class"] == "blunder"


def test_opening_classification():
    from coach_server import _coach
    b = _coach.Board()
    moves = [b.push_san(s) for s in ["e4", "c5", "Nf3", "d6", "d4", "cxd4", "Nxd4", "Nf6", "Nc3", "a6"]]
    eco, name = openings.classify(_coach.START_FEN, moves)
    assert eco == "B90" and "Najdorf" in name


def test_srs_review_moves_due_date():
    import datetime as dt
    now = dt.datetime(2026, 1, 1, tzinfo=dt.timezone.utc)
    row = srs.new_card_row(1, now)
    good = srs.review(row, True, 20_000, now)
    bad = srs.review(row, False, 20_000, now)
    assert good["reps"] == 1 and bad["lapses"] == 1
    assert good["due"] > row["due"]
