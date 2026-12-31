"""Tests for gui/backend/server.py: ENIBridge.generate_sample() and create_app().

test_gui_ws_sample_count.py checks that the payload carries one sample per
channel. These tests check the rest of the payload: its fields, the signal
values, the intent schedule, the band powers, and that it can be sent as JSON.
Randomness is fixed with random.seed(), or replaced so each value is exact.

The create_app() tests need FastAPI, uvicorn and httpx (for TestClient). CI
installs only pytest, numpy and pandas, so they skip there.

The /ws loop is changed by open PR #160 (one bridge per client, `running`
counted per client), so only what holds before and after it is tested: the
first message, and `running` while a client is connected.
"""
import contextlib
import importlib.util
import io
import json
import math
import os
import random
from unittest import mock

import pytest

_SERVER = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "gui", "backend", "server.py",
)


def _load_server():
    spec = importlib.util.spec_from_file_location("eni_gui_server_bridge_test", _SERVER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


server = _load_server()
ENIBridge = server.ENIBridge

INTENTS = ["idle", "move_left", "move_right", "select", "attention",
           "motor_intent", "scroll_up"]


@pytest.fixture
def no_noise():
    """random.gauss(mu, sigma) returns mu, so every value is exact."""
    with mock.patch.object(server.random, "gauss", side_effect=lambda mu, sigma: mu):
        yield


# ---------------------------------------------------------------------------
# ENIBridge
# ---------------------------------------------------------------------------

def test_constructor_defaults_and_arguments():
    b = ENIBridge()
    assert (b.provider_type, b.sample_rate, b.channels) == ("simulator", 256, 64)
    assert b.running is False
    b = ENIBridge("hardware", sample_rate=500, channels=8)
    assert (b.provider_type, b.sample_rate, b.channels) == ("hardware", 500, 8)


def test_payload_fields():
    random.seed(1234)
    with mock.patch.object(server.time, "time", return_value=1700000000.5):
        p = ENIBridge(channels=4).generate_sample()
    assert set(p) == {"type", "samples", "num_channels", "timestamp", "intent", "band_power"}
    assert p["type"] == "neural_data"
    assert p["num_channels"] == 4
    assert p["timestamp"] == 1700000000.5
    assert set(p["intent"]) == {"type", "intent", "confidence", "class_id"}
    assert p["intent"]["type"] == "intent"
    assert set(p["band_power"]) == {"delta", "theta", "alpha", "beta", "gamma"}
    assert all(isinstance(v, float) for v in p["samples"])


def test_payload_is_json_serialisable():
    random.seed(7)
    p = ENIBridge(channels=3).generate_sample()
    assert json.loads(json.dumps(p)) == p


def test_samples_are_alpha_plus_beta_without_noise(no_noise):
    b = ENIBridge(sample_rate=256, channels=5)
    for tick in (1, 2):
        p = b.generate_sample()
        t = tick / 256
        for ch, value in enumerate(p["samples"]):
            want = (10.0 * math.sin(2 * math.pi * 10.0 * t + ch * 0.1)
                    + 5.0 * math.sin(2 * math.pi * 20.0 * t + ch * 0.2))
            assert value == pytest.approx(want, abs=1e-12), (tick, ch)


def test_sample_range_with_fixed_seed():
    random.seed(42)
    b = ENIBridge(channels=64)
    for _ in range(50):
        for value in b.generate_sample()["samples"]:
            # |alpha| <= 10, |beta| <= 5, noise sigma 2: 6 sigma is far beyond
            # anything the fixed seed draws
            assert -27.0 < value < 27.0


def test_same_seed_gives_same_samples():
    random.seed(99)
    a = ENIBridge(channels=8).generate_sample()
    random.seed(99)
    b = ENIBridge(channels=8).generate_sample()
    assert a["samples"] == b["samples"]
    assert a["band_power"] == b["band_power"]


def test_noise_has_sigma_two():
    with mock.patch.object(server.random, "gauss", return_value=0.0) as gauss:
        ENIBridge(channels=3).generate_sample()
    noise_calls = [c for c in gauss.call_args_list if c.args == (0, 2.0)]
    assert len(noise_calls) == 3, "one gauss(0, 2.0) draw per channel"


def test_zero_channels_gives_no_samples():
    random.seed(0)
    p = ENIBridge(channels=0).generate_sample()
    assert p["samples"] == []
    assert p["num_channels"] == 0


def test_tick_advances_per_call_and_per_bridge():
    a, b = ENIBridge(), ENIBridge()
    random.seed(0)
    a.generate_sample()
    a.generate_sample()
    assert a._tick == 2
    assert b._tick == 0


def test_intent_schedule(no_noise):
    # sample_rate 1: t = tick seconds; the intent changes every 2 s and wraps
    b = ENIBridge(sample_rate=1, channels=1)
    seen = [b.generate_sample()["intent"] for _ in range(16)]  # t = 1 .. 16
    for t, intent in enumerate(seen, start=1):
        idx = (t // 2) % len(INTENTS)
        assert intent["intent"] == INTENTS[idx], t
        assert intent["class_id"] == idx, t
    assert seen[0]["intent"] == "idle"                 # t = 1
    assert seen[1]["intent"] == "move_left"            # t = 2
    assert seen[12]["intent"] == "scroll_up"           # t = 13
    assert seen[13]["intent"] == "idle"                # t = 14 wraps


def test_confidence_follows_the_sine_and_stays_in_range(no_noise):
    b = ENIBridge(sample_rate=4, channels=1)
    for tick in range(1, 60):
        conf = b.generate_sample()["intent"]["confidence"]
        t = tick / 4
        assert conf == pytest.approx(0.5 + 0.3 * math.sin(t * 0.8))
        assert 0.2 - 1e-12 <= conf <= 0.8 + 1e-12


def test_band_power_values(no_noise):
    b = ENIBridge(sample_rate=1, channels=1)
    p = b.generate_sample()  # t = 1
    bp = p["band_power"]
    assert bp["delta"] == 5
    assert bp["theta"] == 3
    assert bp["gamma"] == 1
    assert bp["alpha"] == pytest.approx(10 + 3 * math.sin(1.0))
    assert bp["beta"] == pytest.approx(5 + 2 * math.cos(1.0))


def test_band_power_is_never_negative():
    # A negative draw is folded by abs(): force one for each random band
    with mock.patch.object(server.random, "gauss", side_effect=lambda mu, sigma: -mu - 1.0):
        bp = ENIBridge(channels=0).generate_sample()["band_power"]
    assert bp["delta"] == 6.0
    assert bp["theta"] == 4.0
    assert bp["gamma"] == 2.0
    random.seed(5)
    b = ENIBridge(channels=0)
    for _ in range(200):
        assert all(v >= 0.0 for v in b.generate_sample()["band_power"].values())


# ---------------------------------------------------------------------------
# create_app
# ---------------------------------------------------------------------------

def test_create_app_without_fastapi_returns_none():
    out = io.StringIO()
    with mock.patch.object(server, "HAS_FASTAPI", False), contextlib.redirect_stdout(out):
        assert server.create_app() is None
    assert "fastapi" in out.getvalue()


@pytest.fixture
def client():
    pytest.importorskip("fastapi")
    pytest.importorskip("httpx")
    if not server.HAS_FASTAPI:
        pytest.skip("server.py needs both fastapi and uvicorn")
    from fastapi.testclient import TestClient
    app = server.create_app()
    assert app is not None
    with TestClient(app) as c:
        yield c


def test_status_route(client):
    r = client.get("/api/status")
    assert r.status_code == 200
    assert r.json() == {
        "version": "0.2.0",
        "provider": "simulator",
        "sample_rate": 256,
        "channels": 64,
        "running": False,
    }


def test_app_metadata():
    pytest.importorskip("fastapi")
    if not server.HAS_FASTAPI:
        pytest.skip("server.py needs both fastapi and uvicorn")
    app = server.create_app()
    assert (app.title, app.version) == ("eNI GUI Backend", "0.2.0")
    paths = {route.path for route in app.routes}
    assert {"/ws", "/api/status"} <= paths


def test_unknown_route_is_404(client):
    assert client.get("/api/nothing").status_code == 404


def test_websocket_streams_payloads(client):
    with client.websocket_connect("/ws") as ws:
        first = ws.receive_json()
        second = ws.receive_json()
        status = client.get("/api/status").json()
    for p in (first, second):
        assert p["type"] == "neural_data"
        assert p["num_channels"] == 64
        assert len(p["samples"]) == 64
        assert p["intent"]["intent"] in INTENTS
        assert 0.0 <= p["intent"]["confidence"] <= 1.0
    assert second["timestamp"] >= first["timestamp"]
    assert status["running"] is True
