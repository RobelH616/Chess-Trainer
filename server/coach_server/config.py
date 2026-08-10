"""Paths and settings, overridable by environment variables."""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
_exe = ".exe" if sys.platform == "win32" else ""

ENGINE_PATH = Path(os.environ.get("COACH_ENGINE", ROOT / "engine" / "build" / f"coach_uci{_exe}"))
DB_PATH = Path(os.environ.get("COACH_DB", ROOT / "data" / "coach.db"))
WEB_DIST = Path(os.environ.get("COACH_WEB_DIST", ROOT / "web" / "dist"))
DEFAULT_MOVETIME_MS = int(os.environ.get("COACH_MOVETIME_MS", "1000"))
ANALYSIS_DEPTH = int(os.environ.get("COACH_ANALYSIS_DEPTH", "10"))
