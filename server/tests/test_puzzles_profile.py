import datetime as dt

import pytest

from coach_server.analysis import AnalysisService
from coach_server.profile import ProfileService, wilson
from coach_server.puzzles import PuzzleService

FOOLS = """[White "Me"]
[Black "Them"]
[Result "0-1"]

1. f3 e5 2. g4 Qh4# 0-1
"""
FORK_MISSED = """[White "Me"]
[Black "Them"]
[SetUp "1"]
[FEN "r3k3/8/8/1N6/8/8/8/4K3 w - - 0 1"]
[Result "*"]

1. Kd2 *
"""


@pytest.fixture
def seeded(db):
    an = AnalysisService(db, depth=6, hash_mb=8)
    an.analyse_pgn(FOOLS, player="Me")
    an.analyse_pgn(FORK_MISSED, player="Me")
    return db


def test_wilson_interval_widens_with_few_samples():
    lo3, hi3 = wilson(2, 3)
    lo300, hi300 = wilson(200, 300)
    assert hi3 - lo3 > 3 * (hi300 - lo300)
    assert lo300 < 200 / 300 < hi300


def test_puzzle_queue_and_attempts(seeded):
    ps = PuzzleService(seeded, check_depth=6)
    later = dt.datetime.now(dt.timezone.utc) + dt.timedelta(minutes=1)
    p = ps.next(now=later)
    assert p is not None
    # Wrong: repeating the original mistake.
    r = ps.attempt(p["mistake_id"], p["your_move"], 5000)
    assert r["correct"] is False
    # The fork puzzle: the engine's move is correct.
    fork = next(x for x in (ps.get(m["mistake_id"]) for m in seeded.query("SELECT mistake_id FROM cards"))
                if x["fen"].startswith("r3k3"))
    r = ps.attempt(fork["mistake_id"], "b5c7", 4000)
    assert r["correct"] is True and r["best_san"] == "Nc7+"
    assert r["next_due"] > dt.datetime.now(dt.timezone.utc).isoformat()
    assert ps.stats()["reviewed_today"] == 2
    with pytest.raises(ValueError):
        ps.attempt(fork["mistake_id"], "a1a8", 100)


def test_profile_reports_rates(seeded):
    prof = ProfileService(seeded).summary()
    assert prof["games_analysed"] == 2
    fork = next(m for m in prof["motifs"] if m["motif"] == "fork")
    assert fork["k"] == 1 and fork["n"] == 1 and fork["reliable"] is False
    tags = {t["tag"] for t in prof["mistake_tags"]}
    assert {"allowed_mate", "missed_fork"} <= tags
    assert {p["key"] for p in prof["phases"]} >= {"opening"}
    assert len(prof["timeline"]) == 2
