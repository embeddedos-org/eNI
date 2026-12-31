# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""bindings/python can load the library that ENI_BUILD_SHARED=ON builds."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LIB_NAME = {"linux": "libeni_common.so", "darwin": "libeni_common.dylib"}.get(sys.platform)

# Runs in its own interpreter: the package is called eni, like others here.
ROUND_TRIP = """
import ctypes, json, sys
sys.path.insert(0, sys.argv[1])
from eni import data_formats
data_formats._lib = ctypes.CDLL(sys.argv[2])
header = {"patient": "P1", "num_channels": 1, "record_duration": 1.0, "channels": [
    {"label": "Fp1", "physical_min": -100.0, "physical_max": 100.0, "samples_per_record": 2}]}
data_formats.write_edf(sys.argv[3], header, [[100.0, -100.0]])
back = data_formats.read_edf(sys.argv[3])
print(json.dumps([back["header"]["patient"], back["records"][0]]))
"""


@unittest.skipUnless(LIB_NAME and shutil.which("cmake") and shutil.which("cc"),
                     "needs CMake and a C compiler on Linux or macOS")
class TestSharedLibrary(unittest.TestCase):
    def _run(self, *cmd):
        result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                universal_newlines=True)
        self.assertEqual(result.returncode, 0, result.stdout)
        return result.stdout

    def test_edf_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = os.path.join(tmp, "build")
            self._run("cmake", "-S", ROOT, "-B", build, "-DENI_BUILD_SHARED=ON")
            self._run("cmake", "--build", build, "--target", "eni_common_shared")
            # The directory and name that data_formats.py looks for
            lib = os.path.join(build, "common", LIB_NAME)
            out = self._run(sys.executable, "-c", ROUND_TRIP,
                            os.path.join(ROOT, "bindings", "python"), lib,
                            os.path.join(tmp, "x.edf"))
        self.assertEqual(json.loads(out.splitlines()[-1]), ["P1", [100.0, -100.0]])


if __name__ == "__main__":
    unittest.main()
