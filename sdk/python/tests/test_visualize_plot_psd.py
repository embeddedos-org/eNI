"""plot_psd accepts what DSPPipeline.compute_psd returns.

This file lives beside the SDK, not in tests/: that suite runs with --cov=.
and a coverage floor, and loading sdk/python/eni/visualize.py there puts its
matplotlib paths, which CI cannot run, into the total (see ci.yml).
"""
import importlib.util
import os
import sys
import unittest
from unittest.mock import MagicMock, patch

import numpy as np

_SDK_VISUALIZE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "eni", "visualize.py",
)

BAND_COUNT = 5  # delta, theta, alpha, beta, gamma


class TestPlotPsdAcceptsComputePsdOutput(unittest.TestCase):
    """plot_psd must accept the list DSPPipeline.compute_psd returns.

    compute_psd returns ``psd.tolist()``; indexing a Python list with a numpy
    boolean mask raises TypeError. matplotlib is stubbed (it is not installed
    in CI); numpy is real so the masking behaves as it does for users.
    """

    def test_list_psd_is_shaded_per_band(self):
        spec = importlib.util.spec_from_file_location(
            "eni_sdk_visualize_psd_for_test", _SDK_VISUALIZE)
        visualize = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(visualize)

        ax = MagicMock(name="ax")
        plt = MagicMock(name="pyplot")
        plt.subplots.return_value = (MagicMock(name="fig"), ax)
        matplotlib = MagicMock(name="matplotlib")
        matplotlib.pyplot = plt

        sr, fft = 256, 256
        psd = [float(i) for i in range(fft // 2)]  # a list, like compute_psd
        with patch.dict(sys.modules, {"matplotlib": matplotlib,
                                      "matplotlib.pyplot": plt}):
            visualize.plot_psd(psd, sample_rate=sr, fft_size=fft)

        self.assertEqual(ax.fill_between.call_count, BAND_COUNT)
        # Alpha band [8, 13) Hz at 1 Hz/bin: bins 8..12, PSD values 8..12.
        alpha_call = ax.fill_between.call_args_list[2]
        np.testing.assert_allclose(alpha_call.args[0], [8, 9, 10, 11, 12])
        np.testing.assert_allclose(alpha_call.args[1], [8, 9, 10, 11, 12])


if __name__ == "__main__":
    unittest.main()
