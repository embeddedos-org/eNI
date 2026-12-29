"""Regression test: one GUI WebSocket client leaving must not stop the others.

The /ws handler looped ``while bridge.running`` on a bridge shared by every
connection and cleared ``bridge.running`` when its own client disconnected,
so the first client to leave ended every other client's stream. The loop is
now per connection (``stream_samples``). This test drives it with fake
websockets, so it needs neither FastAPI nor a network socket and runs in the
plain ``pytest tests/`` job.
"""
import asyncio
import importlib.util
import os
import unittest

_SERVER = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "gui", "backend", "server.py",
)


def _load_server():
    spec = importlib.util.spec_from_file_location("eni_gui_server_multi", _SERVER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


server = _load_server()


class FakeWebSocket:
    """Accepts ``limit`` messages, then behaves like a closed client."""

    def __init__(self, limit=None):
        self.limit = limit
        self.sent = []
        self.accepted = False

    async def accept(self):
        self.accepted = True

    async def send_json(self, data):
        if self.limit is not None and len(self.sent) >= self.limit:
            raise server.WebSocketDisconnect()
        self.sent.append(data)


class TestMultiClientStreaming(unittest.TestCase):
    def test_disconnect_does_not_stop_other_clients(self):
        async def scenario():
            leaver = FakeWebSocket(limit=2)
            stayer = FakeWebSocket()
            bridge = server.ENIBridge(channels=4)
            stay_task = asyncio.ensure_future(
                server.stream_samples(stayer, server.ENIBridge(channels=4), fps=1000))
            # The leaver's handler returns once its client disconnects.
            await asyncio.wait_for(server.stream_samples(leaver, bridge, fps=1000), 2)
            sent_when_left = len(stayer.sent)
            await asyncio.sleep(0.05)
            still_running = not stay_task.done()
            stay_task.cancel()
            try:
                await stay_task
            except asyncio.CancelledError:
                pass
            return leaver, stayer, sent_when_left, still_running

        leaver, stayer, sent_when_left, still_running = asyncio.run(scenario())
        self.assertTrue(leaver.accepted)
        self.assertEqual(len(leaver.sent), 2)
        self.assertTrue(still_running, "the remaining client's stream ended")
        self.assertGreater(len(stayer.sent), sent_when_left,
                           "the remaining client stopped receiving samples")

    def test_disconnect_returns_cleanly(self):
        ws = FakeWebSocket(limit=0)
        asyncio.run(asyncio.wait_for(
            server.stream_samples(ws, server.ENIBridge(channels=2), fps=1000), 2))
        self.assertTrue(ws.accepted)
        self.assertEqual(ws.sent, [])


if __name__ == "__main__":
    unittest.main()
