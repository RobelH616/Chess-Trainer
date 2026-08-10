"""FastAPI application: REST + WebSocket API, and the built web app."""
import asyncio
import contextlib
import logging

from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel

from . import _coach, config
from .analysis import AnalysisService
from .db import Database
from .games import GameError, GameService
from .profile import ProfileService
from .puzzles import PuzzleService
from .steering import SteeringService
from .uci import Info, UciEngine

log = logging.getLogger("coach")


class NewGame(BaseModel):
    colour: str = "white"
    movetime_ms: int = config.DEFAULT_MOVETIME_MS
    start_fen: str = _coach.START_FEN
    steer: bool = True  # aim the game at the player's past mistakes (within a fair margin)


class MoveIn(BaseModel):
    uci: str


class AttemptIn(BaseModel):
    uci: str
    time_ms: int | None = None


class ImportIn(BaseModel):
    pgn: str
    player: str | None = None  # name in the White/Black headers that is "you"
    analyse: bool = True


def white_score(info: Info, turn: str) -> dict:
    """Convert a side-to-move engine score into White's point of view."""
    sign = 1 if turn == "w" else -1
    return {"cp": None if info.cp is None else sign * info.cp,
            "mate": None if info.mate is None else sign * info.mate}


def create_app(db_path=None, engine_path=None, analysis_depth=None) -> FastAPI:
    db = Database(db_path or config.DB_PATH)
    analysis = AnalysisService(db, depth=analysis_depth or config.ANALYSIS_DEPTH)
    games = GameService(db, on_finished=analysis.submit)
    puzzles = PuzzleService(db)
    profile = ProfileService(db)
    steering = SteeringService(db)
    analysis.listeners.append(steering.invalidate)
    engine_opts: dict = {}  # last values sent to the engine, to avoid resending
    engine = UciEngine(engine_path or config.ENGINE_PATH)

    @contextlib.asynccontextmanager
    async def lifespan(app: FastAPI):
        await asyncio.to_thread(engine.start)
        yield
        engine.close()

    app = FastAPI(title="Chess Coach", lifespan=lifespan)
    app.state.db, app.state.games, app.state.engine, app.state.analysis = db, games, engine, analysis

    async def engine_reply(game_id: int, on_info=None) -> dict:
        """Let the engine move if it is its turn. Returns the new state."""
        st = games.state(game_id)
        if st["status"] != "playing" or st["human_to_move"]:
            return st
        if st["steer"]:
            pick = await asyncio.to_thread(steering.opening_move, st["start_fen"], st["moves"])
            if pick:
                log.info("game %s: opening steer %s (value %.2f)", game_id, pick["uci"], pick["value"])
                return games.push(game_id, pick["uci"], by_engine=True)
        targets = await asyncio.to_thread(steering.coach_targets) if st["steer"] else ""
        margin = steering.margin_cp if (st["steer"] and targets) else 0
        for name, value in (("CoachTargets", targets or "<empty>"), ("SteerMargin", margin)):
            if engine_opts.get(name) != value:
                await engine.setoption(name, value)
                engine_opts[name] = value
        best, _ = await engine.go(st["start_fen"], st["moves"], st["movetime_ms"], on_info)
        return games.push(game_id, best, by_engine=True)

    # ---------------------------------------------------------------- REST
    @app.api_route("/api/health", methods=["GET", "HEAD"])
    def health():
        return {"ok": True}

    @app.get("/api/games")
    def list_games():
        return games.list()

    @app.post("/api/games")
    async def new_game(body: NewGame):
        try:
            gid = games.create(body.colour, body.movetime_ms, body.start_fen, body.steer)
        except GameError as e:
            raise HTTPException(400, str(e))
        return await engine_reply(gid)

    @app.get("/api/games/{game_id}")
    def get_game(game_id: int):
        try:
            return games.state(game_id)
        except GameError as e:
            raise HTTPException(404, str(e))

    @app.post("/api/games/{game_id}/moves")
    async def play_move(game_id: int, body: MoveIn):
        """Non-streaming move: applies the human move, waits for the engine's reply."""
        try:
            games.push(game_id, body.uci)
        except GameError as e:
            raise HTTPException(400, str(e))
        return await engine_reply(game_id)

    @app.post("/api/games/{game_id}/resign")
    def resign(game_id: int):
        try:
            return games.resign(game_id)
        except GameError as e:
            raise HTTPException(400, str(e))

    @app.get("/api/games/{game_id}/analysis")
    def get_analysis(game_id: int):
        try:
            st = games.state(game_id)
        except GameError as e:
            raise HTTPException(404, str(e))
        return {"game": st, "moves": analysis.game_analysis(game_id)}

    @app.post("/api/games/{game_id}/analyse")
    async def analyse(game_id: int):
        """(Re)analyse a finished game synchronously."""
        try:
            st = games.state(game_id)
        except GameError as e:
            raise HTTPException(404, str(e))
        if st["status"] != "finished":
            raise HTTPException(400, "game is still in progress")
        await asyncio.to_thread(analysis.analyse_game, game_id)
        return {"game": games.state(game_id), "moves": analysis.game_analysis(game_id)}

    @app.post("/api/import")
    def import_pgn(body: ImportIn):
        try:
            ids = analysis.import_pgn(body.pgn, body.player)
        except ValueError as e:
            raise HTTPException(400, str(e))
        if body.analyse:
            for gid in ids:
                analysis.submit(gid)
        return {"imported": ids}

    # ---------------------------------------------------------------- puzzles
    @app.get("/api/puzzles/next")
    def next_puzzle():
        return {"puzzle": puzzles.next(), "stats": puzzles.stats()}

    @app.get("/api/puzzles/stats")
    def puzzle_stats():
        return puzzles.stats()

    @app.get("/api/puzzles/{mistake_id}")
    def get_puzzle(mistake_id: int):
        try:
            return puzzles.get(mistake_id)
        except KeyError:
            raise HTTPException(404, "no such puzzle")

    @app.post("/api/puzzles/{mistake_id}/attempt")
    async def attempt(mistake_id: int, body: AttemptIn):
        try:
            res = await asyncio.to_thread(puzzles.attempt, mistake_id, body.uci, body.time_ms)
        except KeyError:
            raise HTTPException(404, "no such puzzle")
        except ValueError as e:
            raise HTTPException(400, str(e))
        return {**res, "stats": puzzles.stats()}

    # ---------------------------------------------------------------- weakness profile
    @app.get("/api/profile")
    def get_profile():
        return profile.summary()

    # ---------------------------------------------------------------- WebSocket
    @app.websocket("/ws/games/{game_id}")
    async def game_socket(ws: WebSocket, game_id: int):
        """Client → {type: move, uci} | {type: resign}
        Server → {type: state, game} | {type: info, depth, score, pv_san, nodes, nps} | {type: error, message}"""
        await ws.accept()
        loop = asyncio.get_running_loop()
        outbox: asyncio.Queue = asyncio.Queue()

        async def pump():
            while True:
                await ws.send_json(await outbox.get())

        sender = asyncio.create_task(pump())
        try:
            st = games.state(game_id)
        except GameError as e:
            await ws.send_json({"type": "error", "message": str(e)})
            await ws.close()
            sender.cancel()
            return

        async def think():
            st = games.state(game_id)
            if st["status"] != "playing" or st["human_to_move"]:
                return
            board = _coach.Board(st["fen"])
            turn = st["turn"]
            await outbox.put({"type": "thinking"})

            def on_info(info: Info):  # called from the engine thread
                try:
                    pv_san = []
                    b = _coach.Board(st["fen"])
                    for u in info.pv[:12]:
                        pv_san.append(b.push_uci(u))
                except ValueError:
                    pass
                msg = {"type": "info", "depth": info.depth, "score": white_score(info, turn),
                       "pv": info.pv[:12], "pv_san": pv_san, "nodes": info.nodes, "nps": info.nps}
                loop.call_soon_threadsafe(outbox.put_nowait, msg)

            del board
            new = await engine_reply(game_id, on_info)
            await outbox.put({"type": "state", "game": new})

        await outbox.put({"type": "state", "game": st})
        try:
            await think()
            while True:
                msg = await ws.receive_json()
                try:
                    if msg.get("type") == "move":
                        await outbox.put({"type": "state", "game": games.push(game_id, str(msg.get("uci")))})
                        await think()
                    elif msg.get("type") == "resign":
                        await outbox.put({"type": "state", "game": games.resign(game_id)})
                    else:
                        await outbox.put({"type": "error", "message": "unknown message type"})
                except GameError as e:
                    await outbox.put({"type": "error", "message": str(e)})
                    await outbox.put({"type": "state", "game": games.state(game_id)})
        except WebSocketDisconnect:
            pass
        finally:
            # Let queued messages drain briefly, then stop the sender.
            await asyncio.sleep(0)
            sender.cancel()

    # ---------------------------------------------------------------- web app
    if config.WEB_DIST.is_dir():
        app.mount("/assets", StaticFiles(directory=config.WEB_DIST / "assets"), name="assets")

        @app.get("/{path:path}", include_in_schema=False)
        def spa(path: str):
            f = config.WEB_DIST / path
            if path and f.is_file() and config.WEB_DIST in f.resolve().parents:
                return FileResponse(f)
            return FileResponse(config.WEB_DIST / "index.html")

    return app



