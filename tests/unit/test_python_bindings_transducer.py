# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""bindings/python keeps a channel's transducer when reading and writing EDF."""

import os
import subprocess
import sys
import unittest

BINDINGS = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                        "..", "..", "bindings", "python")

# Runs in its own interpreter: the package is called eni, like others here.
# The library is a stand-in that hands the header from create() back to open().
SCRIPT = """
import sys
sys.path.insert(0, sys.argv[1])
from eni import data_formats

class Library:
    def eni_edf_create(self, edf, path, header):
        self.header = header._obj
        return 0
    def eni_edf_open(self, edf, path):
        edf._obj.header = self.header
        return 0
    def __getattr__(self, name):
        return lambda *args: 0

data_formats._lib = Library()
channel = {"label": "Fp1", "transducer": "AgAgCl electrode", "samples_per_record": 1}
data_formats.write_edf("x", {"num_channels": 1, "channels": [channel]}, [])
back = data_formats.read_edf("x")["header"]["channels"][0]
assert back["label"] == "Fp1", back
assert back.get("transducer") == "AgAgCl electrode", back
"""


class TestTransducer(unittest.TestCase):
    def test_transducer_round_trip(self):
        result = subprocess.run([sys.executable, "-c", SCRIPT, BINDINGS],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                universal_newlines=True)
        self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == "__main__":
    unittest.main()
