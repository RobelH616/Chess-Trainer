"""SQLite storage, plain SQL. One connection guarded by a lock: this is a
single-user app and SQLite serialises writes anyway."""
import sqlite3
import threading
from contextlib import contextmanager
from pathlib import Path

SCHEMA = """
CREATE TABLE IF NOT EXISTS games(
    id              INTEGER PRIMARY KEY,
    pgn             TEXT,
    played_at       TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now')),
    colour          TEXT NOT NULL,              -- the human's colour: 'white' | 'black'
    result          TEXT NOT NULL DEFAULT '*',  -- '1-0' | '0-1' | '1/2-1/2' | '*'
    opening_eco     TEXT,
    opening_name    TEXT,
    start_fen       TEXT NOT NULL,
    moves_uci       TEXT NOT NULL DEFAULT '',   -- space separated
    status          TEXT NOT NULL DEFAULT 'playing',  -- 'playing' | 'finished'
    termination     TEXT,
    engine_movetime INTEGER,
    source          TEXT NOT NULL DEFAULT 'play',     -- 'play' | 'import'
    analysed        INTEGER NOT NULL DEFAULT 0,
    steer           INTEGER NOT NULL DEFAULT 1   -- aim this game at the player's weaknesses
);
CREATE TABLE IF NOT EXISTS moves(
    id          INTEGER PRIMARY KEY,
    game_id     INTEGER NOT NULL REFERENCES games(id) ON DELETE CASCADE,
    ply         INTEGER NOT NULL,       -- 0-based half-move index
    fen_before  TEXT NOT NULL,
    played      TEXT NOT NULL,          -- UCI
    played_san  TEXT NOT NULL,
    best        TEXT,                   -- UCI
    best_san    TEXT,
    cp_before   INTEGER,                -- mover's point of view
    cp_after    INTEGER,
    wp_before   REAL,                   -- mover's win probability
    wp_after    REAL,
    class       TEXT NOT NULL DEFAULT 'ok',  -- ok | inaccuracy | mistake | blunder
    by_human    INTEGER NOT NULL DEFAULT 1,
    phase       TEXT,                   -- opening | middlegame | endgame
    UNIQUE(game_id, ply)
);
CREATE TABLE IF NOT EXISTS mistakes(
    id        INTEGER PRIMARY KEY,
    move_id   INTEGER NOT NULL UNIQUE REFERENCES moves(id) ON DELETE CASCADE,
    motifs    TEXT NOT NULL DEFAULT '[]',   -- JSON [{tag, squares}]
    features  BLOB
);
CREATE TABLE IF NOT EXISTS opportunities(
    id       INTEGER PRIMARY KEY,
    move_id  INTEGER NOT NULL REFERENCES moves(id) ON DELETE CASCADE,
    motif    TEXT NOT NULL,
    taken    INTEGER NOT NULL
);
CREATE TABLE IF NOT EXISTS cards(
    mistake_id  INTEGER PRIMARY KEY REFERENCES mistakes(id) ON DELETE CASCADE,
    due         TEXT NOT NULL,
    stability   REAL,
    difficulty  REAL,
    reps        INTEGER NOT NULL DEFAULT 0,
    lapses      INTEGER NOT NULL DEFAULT 0,
    state       INTEGER NOT NULL DEFAULT 0,
    last_review TEXT,
    card_json   TEXT                     -- full serialised FSRS card
);
CREATE TABLE IF NOT EXISTS attempts(
    id          INTEGER PRIMARY KEY,
    mistake_id  INTEGER NOT NULL REFERENCES mistakes(id) ON DELETE CASCADE,
    at          TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now')),
    correct     INTEGER NOT NULL,
    time_ms     INTEGER
);
CREATE INDEX IF NOT EXISTS moves_game ON moves(game_id);
CREATE INDEX IF NOT EXISTS cards_due ON cards(due);
CREATE INDEX IF NOT EXISTS opp_motif ON opportunities(motif);
"""


class Database:
    def __init__(self, path: Path | str):
        if str(path) != ":memory:":
            Path(path).parent.mkdir(parents=True, exist_ok=True)
        self.conn = sqlite3.connect(str(path), check_same_thread=False)
        self.conn.row_factory = sqlite3.Row
        self.conn.execute("PRAGMA foreign_keys = ON")
        self.conn.execute("PRAGMA journal_mode = WAL") if str(path) != ":memory:" else None
        self.conn.executescript(SCHEMA)
        self._migrate()
        self.lock = threading.RLock()

    def _migrate(self) -> None:
        cols = {r[1] for r in self.conn.execute("PRAGMA table_info(games)")}
        if "steer" not in cols:
            self.conn.execute("ALTER TABLE games ADD COLUMN steer INTEGER NOT NULL DEFAULT 1")
            self.conn.commit()

    @contextmanager
    def tx(self):
        """Run statements atomically: commit on success, roll back on error."""
        with self.lock:
            try:
                yield self.conn
                self.conn.commit()
            except BaseException:
                self.conn.rollback()
                raise

    def query(self, sql: str, params=()) -> list[dict]:
        with self.lock:
            return [dict(r) for r in self.conn.execute(sql, params).fetchall()]

    def one(self, sql: str, params=()) -> dict | None:
        rows = self.query(sql, params)
        return rows[0] if rows else None

    def execute(self, sql: str, params=()) -> int:
        with self.tx() as c:
            return c.execute(sql, params).lastrowid
