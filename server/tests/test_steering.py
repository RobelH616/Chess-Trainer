from coach_server import _coach
from coach_server.analysis import AnalysisService
from coach_server.openings import position_key
from coach_server.steering import SteeringService

# The player (White) blundered after 1.e4 e5 2.Nf3 Nc6 ... in one line; a
# second game went 1.e4 c5 and had no mistakes. Steering as Black after 1.e4
# should prefer ...e5 (towards the mistake) if it is within the margin.
GAME_WITH_MISTAKE = """[White "Me"]
[Black "Them"]
[Result "0-1"]

1. e4 e5 2. Nf3 Nc6 3. Bc4 Nd4 4. Nxe5 Qg5 5. Nxf7 Qxg2 6. Rf1 Qxe4+ 7. Be2 Nf3# 0-1
"""
CLEAN_GAME = """[White "Me"]
[Black "Them"]
[Result "*"]

1. e4 c5 2. Nf3 d6 *
"""


def test_opening_steer_prefers_line_with_mistakes(db):
    an = AnalysisService(db, depth=6, hash_mb=8)
    an.analyse_pgn(GAME_WITH_MISTAKE, player="Me")
    an.analyse_pgn(CLEAN_GAME, player="Me")
    assert db.one("SELECT count(*) AS n FROM cards")["n"] > 0
    st = SteeringService(db, margin_cp=60, depth=6)
    b = _coach.Board()
    b.push_san("e4")
    key_e5 = position_key(_coach.Board(b.fen()).fen())
    pick = st.opening_move(_coach.START_FEN, ["e2e4"])
    assert pick is not None
    assert pick["uci"] == "e7e5"
    assert pick["cp"] >= pick["best_cp"] - 60
    assert st.value(key_e5) >= 0


def test_no_steer_without_history(db):
    st = SteeringService(db)
    assert st.opening_move(_coach.START_FEN, ["e2e4"]) is None
    assert st.coach_targets() == ""


def test_coach_targets_format(db):
    an = AnalysisService(db, depth=6, hash_mb=8)
    an.analyse_pgn(GAME_WITH_MISTAKE, player="Me")
    t = SteeringService(db).coach_targets()
    first = t.split(",")[0]
    hexpart, weight = first.split(":")
    assert len(hexpart) == 2 * 79 and float(weight) > 0
