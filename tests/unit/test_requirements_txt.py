"""requirements.txt must cover what the Python code in the repository imports.

The SDK under sdk/python has its own setup.py; see
test_python_sdk_requirements.py for that one.
"""
import ast
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class TestRequirements(unittest.TestCase):
    def test_network_client_imports_are_listed(self):
        lines = (ROOT / "requirements.txt").read_text(encoding="utf-8").split()
        listed = {re.split(r"[<>=!~\[;]", line, maxsplit=1)[0].lower() for line in lines}
        tree = ast.parse((ROOT / "network" / "ip_geolocator.py").read_text(encoding="utf-8"))
        imported = {alias.name.split(".")[0] for node in tree.body
                    if isinstance(node, ast.Import) for alias in node.names}
        self.assertIn("requests", imported)
        self.assertLessEqual(imported, listed)


if __name__ == "__main__":
    unittest.main()
