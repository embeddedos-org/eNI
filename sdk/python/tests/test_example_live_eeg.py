"""The live EEG example must analyse time, not the electrode array.

It used to pass packet["samples"], one simultaneous sample per channel, to
the DSP and the decoder as if it were 64 successive samples.
"""
import contextlib
import importlib.util
import io
import os
import re
import sys
import time
import unittest
from unittest import mock

_SDK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, _SDK)


class TestLiveEegExample(unittest.TestCase):
    def test_reported_alpha_power_is_that_of_the_signal(self):
        spec = importlib.util.spec_from_file_location(
            "eni_example_live_eeg", os.path.join(_SDK, "examples", "live_eeg.py"))
        example = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(example)

        # Simulated clock: the example then runs without waiting.
        clock = [1000.0]

        def sleep(seconds):
            clock[0] += seconds

        out = io.StringIO()
        with mock.patch.object(time, "time", lambda: clock[0]), \
             mock.patch.object(time, "perf_counter", lambda: clock[0]), \
             mock.patch.object(time, "sleep", sleep), \
             contextlib.redirect_stdout(out):
            example.main()

        alphas = [float(a) for a in re.findall(r"alpha=([\d.]+)", out.getvalue())]
        self.assertTrue(alphas)
        for alpha in alphas:
            # The synthetic alpha component is 8 * sin(2 pi 10 t): power 32.
            self.assertAlmostEqual(alpha, 32.0, delta=5.0)


if __name__ == "__main__":
    unittest.main()
