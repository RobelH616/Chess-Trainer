import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from coach_server import config  # noqa: E402
from coach_server.app import create_app  # noqa: E402
from coach_server.db import Database  # noqa: E402


@pytest.fixture
def db():
    return Database(":memory:")


@pytest.fixture
def client(tmp_path):
    from fastapi.testclient import TestClient

    if not config.ENGINE_PATH.exists():
        pytest.skip(f"engine not built at {config.ENGINE_PATH}")
    app = create_app(db_path=tmp_path / "test.db")
    with TestClient(app) as c:
        yield c
