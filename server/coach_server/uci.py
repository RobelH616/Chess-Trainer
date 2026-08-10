"""UCI client for the engine executable.

A reader thread turns stdout into a queue so we never block on a pipe; the
async wrappers run the blocking parts in worker threads. (Thread-based rather
than asyncio subprocesses so it behaves the same under every event loop on
Windows.)"""
import asyncio
import queue
import subprocess
import threading
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable


@dataclass
class Info:
    depth: int = 0
    multipv: int = 1
    cp: int | None = None      # side-to-move relative
    mate: int | None = None
    nodes: int = 0
    nps: int = 0
    time_ms: int = 0
    pv: list[str] = field(default_factory=list)


def parse_info(line: str) -> Info | None:
    tok = line.split()
    if not tok or tok[0] != "info" or "pv" not in tok or "score" not in tok:
        return None
    info = Info()
    i = 1
    while i < len(tok):
        t = tok[i]
        if t in ("depth", "multipv", "nodes", "nps", "time") and i + 1 < len(tok):
            setattr(info, {"time": "time_ms"}.get(t, t), int(tok[i + 1]))
            i += 2
        elif t == "score" and i + 2 < len(tok):
            if tok[i + 1] == "cp":
                info.cp = int(tok[i + 2])
            elif tok[i + 1] == "mate":
                info.mate = int(tok[i + 2])
            i += 3
        elif t == "pv":
            info.pv = tok[i + 1:]
            break
        else:
            i += 1
    return info


class UciEngine:
    def __init__(self, path: Path | str):
        self.path = str(path)
        self.proc: subprocess.Popen | None = None
        self.lines: queue.Queue[str | None] = queue.Queue()
        self.lock = asyncio.Lock()

    def start(self) -> None:
        self.proc = subprocess.Popen([self.path], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     text=True, bufsize=1)
        threading.Thread(target=self._reader, daemon=True).start()
        self._send("uci")
        self._wait("uciok")
        self._send("isready")
        self._wait("readyok")

    def _reader(self) -> None:
        assert self.proc and self.proc.stdout
        for line in self.proc.stdout:
            self.lines.put(line.strip())
        self.lines.put(None)

    def _send(self, cmd: str) -> None:
        assert self.proc and self.proc.stdin
        self.proc.stdin.write(cmd + "\n")
        self.proc.stdin.flush()

    def _wait(self, prefix: str, on_line: Callable[[str], None] | None = None, timeout: float = 120) -> str:
        while True:
            line = self.lines.get(timeout=timeout)
            if line is None:
                raise RuntimeError("engine process exited")
            if on_line:
                on_line(line)
            if line.startswith(prefix):
                return line

    def _go(self, start_fen: str, moves: list[str], movetime_ms: int,
            on_info: Callable[[Info], None] | None) -> tuple[str, Info | None]:
        pos = f"position fen {start_fen}" + (" moves " + " ".join(moves) if moves else "")
        self._send(pos)
        self._send(f"go movetime {movetime_ms}")
        last: list[Info | None] = [None]

        def handle(line: str) -> None:
            info = parse_info(line)
            if info and info.multipv == 1:
                last[0] = info
                if on_info:
                    on_info(info)

        best = self._wait("bestmove", handle, timeout=movetime_ms / 1000 + 30).split()[1]
        return best, last[0]

    def _setoption(self, name: str, value) -> None:
        self._send(f"setoption name {name} value {value}")
        self._send("isready")
        self._wait("readyok")

    async def setoption(self, name: str, value) -> None:
        async with self.lock:
            await asyncio.to_thread(self._setoption, name, value)

    async def go(self, start_fen: str, moves: list[str], movetime_ms: int,
                 on_info: Callable[[Info], None] | None = None) -> tuple[str, Info | None]:
        async with self.lock:
            return await asyncio.to_thread(self._go, start_fen, moves, movetime_ms, on_info)

    def close(self) -> None:
        if self.proc and self.proc.poll() is None:
            try:
                self._send("quit")
                self.proc.wait(timeout=3)
            except Exception:
                self.proc.kill()
