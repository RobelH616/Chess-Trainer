def test_play_over_rest(client):
    st = client.post("/api/games", json={"colour": "white", "movetime_ms": 50}).json()
    assert st["human_to_move"] and len(st["legal"]) == 20
    st = client.post(f"/api/games/{st['id']}/moves", json={"uci": "e2e4"}).json()
    assert len(st["moves"]) == 2 and st["human_to_move"]
    bad = client.post(f"/api/games/{st['id']}/moves", json={"uci": "e1e8"})
    assert bad.status_code == 400


def test_engine_moves_first_as_white(client):
    st = client.post("/api/games", json={"colour": "black", "movetime_ms": 50}).json()
    assert len(st["moves"]) == 1 and st["human_to_move"]


def test_websocket_streams_info_then_state(client):
    st = client.post("/api/games", json={"colour": "white", "movetime_ms": 100}).json()
    with client.websocket_connect(f"/ws/games/{st['id']}") as ws:
        assert ws.receive_json()["type"] == "state"
        ws.send_json({"type": "move", "uci": "d2d4"})
        types = []
        while True:
            m = ws.receive_json()
            types.append(m["type"])
            if m["type"] == "info":
                assert m["pv_san"] and ("cp" in m["score"])
            if m["type"] == "state" and len(m["game"]["moves"]) == 2:
                break
        assert "thinking" in types and "info" in types
        ws.send_json({"type": "move", "uci": "a1a8"})
        assert ws.receive_json()["type"] == "error"


def test_game_list_and_resign(client):
    st = client.post("/api/games", json={"colour": "white", "movetime_ms": 50}).json()
    client.post(f"/api/games/{st['id']}/resign")
    games = client.get("/api/games").json()
    assert games[0]["id"] == st["id"] and games[0]["result"] == "0-1"
