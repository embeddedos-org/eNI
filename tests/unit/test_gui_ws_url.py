"""The dashboard must open the WebSocket route the backend serves."""
import os
import re
import unittest

_GUI = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "gui",
)


def _read(*parts):
    with open(os.path.join(_GUI, *parts), encoding="utf-8") as f:
        return f.read()


class TestWebSocketUrl(unittest.TestCase):
    def test_dashboard_url_is_a_backend_route(self):
        server = _read("backend", "server.py")
        port = re.search(r"port=(\d+)", server).group(1)
        route = re.search(r'@app\.websocket\("([^"]+)"\)', server).group(1)
        url = re.search(r'new WebSocket\("([^"]+)"\)', _read("src", "App.tsx")).group(1)
        self.assertEqual(url, "ws://localhost:%s%s" % (port, route))


if __name__ == "__main__":
    unittest.main()
