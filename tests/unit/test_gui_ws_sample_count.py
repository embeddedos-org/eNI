"""Regression test for the GUI WebSocket sample count (eNI issue #105).

`ENIBridge.generate_sample()` built one sample per configured channel and then
sent `samples[:8]`, while the same payload advertised `"num_channels":
self.channels`. Any client configured above 8 channels was told it was
receiving 64 channels and handed 8 values, so the payload contradicted itself.

The payload is built without touching FastAPI (the import is guarded behind
HAS_FASTAPI), so this runs in the plain `pytest tests/` job with no extra
dependencies. It is placed under `tests/` deliberately: CI runs exactly
`pytest tests/` and `pytest sdk/python/tests/`, so a test anywhere else would
never run and could not catch the slice coming back.
"""
import contextlib
import importlib.util
import io
import os
import unittest
from unittest import mock

_SERVER = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "gui", "backend", "server.py",
)


def _load_server():
    spec = importlib.util.spec_from_file_location("eni_gui_server_for_test", _SERVER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


server = _load_server()
ENIBridge = server.ENIBridge


class TestWebSocketSampleCount(unittest.TestCase):
    """The payload must carry one sample per channel it claims to carry."""

    def test_sample_count_matches_num_channels(self):
        """Above, at, and below the old hardcoded 8-sample slice."""
        for channels in (1, 4, 8, 9, 32, 64, 128):
            with self.subTest(channels=channels):
                payload = ENIBridge(channels=channels).generate_sample()
                self.assertEqual(payload["num_channels"], channels)
                self.assertEqual(
                    len(payload["samples"]),
                    channels,
                    "payload advertises %d channels but carries %d samples"
                    % (payload["num_channels"], len(payload["samples"])),
                )

    def test_more_than_eight_channels_are_not_truncated(self):
        """The specific regression: 64 channels must not arrive as 8."""
        payload = ENIBridge(channels=64).generate_sample()
        self.assertEqual(len(payload["samples"]), 64)
        self.assertNotEqual(
            len(payload["samples"]), 8, "samples were truncated to the old slice",
        )

    def test_samples_are_distinct_per_channel(self):
        """Guards against satisfying the count with padding.

        Each channel has its own phase offset, so a correct payload carries
        distinct per-channel values rather than a repeated filler value.
        """
        payload = ENIBridge(channels=32).generate_sample()
        self.assertEqual(len(set(payload["samples"])), 32)

    def test_fewer_than_eight_channels_are_exact(self):
        """A 4-channel bridge sends 4 values, not 8 and not a padded 4."""
        payload = ENIBridge(channels=4).generate_sample()
        self.assertEqual(payload["num_channels"], 4)
        self.assertEqual(len(payload["samples"]), 4)


class TestInstallHint(unittest.TestCase):
    """Plain uvicorn has no WebSocket support, so /ws would answer 404."""

    def test_hint_installs_websocket_support(self):
        out = io.StringIO()
        with mock.patch.object(server, "HAS_FASTAPI", False), \
             contextlib.redirect_stdout(out):
            self.assertIsNone(server.create_app())
        self.assertIn("uvicorn[standard]", out.getvalue())


if __name__ == "__main__":
    unittest.main()
