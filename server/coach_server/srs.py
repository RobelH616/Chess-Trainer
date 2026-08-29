"""Spaced repetition (FSRS via py-fsrs) for puzzle cards made from mistakes."""
import datetime as dt
import json

from fsrs import Card, Rating, Scheduler

_scheduler = Scheduler(enable_fuzzing=False)


def utcnow() -> dt.datetime:
    return dt.datetime.now(dt.timezone.utc)


def iso(t: dt.datetime) -> str:
    return t.astimezone(dt.timezone.utc).isoformat(timespec="seconds")


def new_card_row(mistake_id: int, now: dt.datetime | None = None) -> dict:
    card = Card(due=now or utcnow())
    return card_row(mistake_id, card, reps=0, lapses=0)


def card_row(mistake_id: int, card: Card, reps: int, lapses: int) -> dict:
    return {"mistake_id": mistake_id, "due": iso(card.due), "stability": card.stability,
            "difficulty": card.difficulty, "reps": reps, "lapses": lapses, "state": int(card.state),
            "last_review": iso(card.last_review) if card.last_review else None,
            "card_json": json.dumps(card.to_dict())}


def rating_for(correct: bool, time_ms: int | None) -> Rating:
    """Solved fast → Easy, solved → Good, solved slowly → Hard, failed → Again."""
    if not correct:
        return Rating.Again
    if time_ms is not None and time_ms < 8_000:
        return Rating.Easy
    if time_ms is not None and time_ms > 60_000:
        return Rating.Hard
    return Rating.Good


def review(row: dict, correct: bool, time_ms: int | None, now: dt.datetime | None = None) -> dict:
    card = Card.from_dict(json.loads(row["card_json"]))
    card, _ = _scheduler.review_card(card, rating_for(correct, time_ms), review_datetime=now or utcnow())
    return card_row(row["mistake_id"], card, reps=row["reps"] + 1, lapses=row["lapses"] + (0 if correct else 1))


def retrievability(row: dict, now: dt.datetime | None = None) -> float:
    card = Card.from_dict(json.loads(row["card_json"]))
    return _scheduler.get_card_retrievability(card, current_datetime=now or utcnow())
