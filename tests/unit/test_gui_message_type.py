"""The dashboard must handle the message type the backend sends."""
import importlib.util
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


def _backend_payload():
    spec = importlib.util.spec_from_file_location(
        "eni_gui_server_message", os.path.join(_GUI, "backend", "server.py"))
    server = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(server)
    return server.ENIBridge(channels=2).generate_sample()


class TestMessageType(unittest.TestCase):
    def test_dashboard_handles_the_backend_message(self):
        handled = re.findall(r'data\.type === "([^"]+)"', _read("src", "App.tsx"))
        self.assertIn(_backend_payload()["type"], handled)

    def test_intent_is_nested_in_the_message(self):
        # App.tsx reads these two fields from data.intent.
        intent = _backend_payload()["intent"]
        self.assertIsInstance(intent["intent"], str)
        self.assertIsInstance(intent["confidence"], float)


if __name__ == "__main__":
    unittest.main()
