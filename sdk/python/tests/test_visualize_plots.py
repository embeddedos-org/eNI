"""Tests for plot_signal() and plot_topographic() (sdk/python/eni/visualize.py).

plot_psd() and plot_spectrogram() have their own tests
(tests/unit/test_visualize_psd_freqs.py, test_spectrogram_colorbar.py) and are
not repeated here.

These tests draw real figures with matplotlib's non-interactive Agg backend
and read back what was drawn. matplotlib is an optional extra that CI does not
install, so the plotting tests skip there; only the two tests of the
"matplotlib missing" path run without it.

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package.
"""
import importlib.util
import os
import sys
import unittest
from unittest.mock import patch

import numpy as np
import pytest

_SDK_VISUALIZE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "visualize.py",
)


def _load_sdk_visualize():
    spec = importlib.util.spec_from_file_location("eni_sdk_visualize_plots", _SDK_VISUALIZE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


visualize = _load_sdk_visualize()


def _pyplot():
    """Import pyplot on the Agg backend, or skip the calling test."""
    matplotlib = pytest.importorskip("matplotlib")
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    return plt


class _FigureCase(unittest.TestCase):
    def setUp(self):
        self.plt = _pyplot()

    def keep(self, fig):
        self.addCleanup(self.plt.close, fig)
        return fig


class TestPlotSignal(_FigureCase):
    def test_single_channel_1d_input(self):
        samples = [0.0, 1.0, -1.0, 0.5]
        fig = self.keep(visualize.plot_signal(samples, sample_rate=4))
        self.assertEqual(len(fig.axes), 1)
        ax = fig.axes[0]
        self.assertEqual(ax.get_ylabel(), "Ch 0")
        self.assertEqual(ax.get_xlabel(), "Time (s)")
        line = ax.get_lines()[0]
        np.testing.assert_allclose(line.get_xdata(), [0.0, 0.25, 0.5, 0.75])
        np.testing.assert_allclose(line.get_ydata(), samples)
        self.assertEqual(fig._suptitle.get_text(), "Neural Signal")

    def test_multi_channel_rows_and_labels(self):
        data = np.arange(30, dtype=np.float64).reshape(3, 10)
        fig = self.keep(visualize.plot_signal(data, sample_rate=10, title="EEG"))
        self.assertEqual(len(fig.axes), 3)
        self.assertEqual([a.get_ylabel() for a in fig.axes], ["Ch 0", "Ch 1", "Ch 2"])
        for i, ax in enumerate(fig.axes):
            np.testing.assert_allclose(ax.get_lines()[0].get_ydata(), data[i])
            np.testing.assert_allclose(ax.get_lines()[0].get_xdata(), np.arange(10) / 10)
        # Only the bottom axis carries the time label.
        self.assertEqual(fig.axes[-1].get_xlabel(), "Time (s)")
        self.assertEqual(fig.axes[0].get_xlabel(), "")
        self.assertEqual(fig._suptitle.get_text(), "EEG")
        np.testing.assert_allclose(fig.get_size_inches(), [12, 6])

    def test_channel_names_label_rows(self):
        data = np.zeros((2, 8))
        fig = self.keep(visualize.plot_signal(data, channels=["Fz", "Cz"]))
        self.assertEqual([a.get_ylabel() for a in fig.axes], ["Fz", "Cz"])

    def test_fewer_names_than_rows_plots_only_named_rows(self):
        data = np.arange(24, dtype=np.float64).reshape(3, 8)
        fig = self.keep(visualize.plot_signal(data, channels=["Fz", "Cz"]))
        self.assertEqual(len(fig.axes), 2)
        np.testing.assert_allclose(fig.axes[1].get_lines()[0].get_ydata(), data[1])

    def test_more_names_than_rows_plots_every_row(self):
        data = np.zeros((2, 8))
        fig = self.keep(visualize.plot_signal(data, channels=["Fz", "Cz", "Pz"]))
        self.assertEqual([a.get_ylabel() for a in fig.axes], ["Fz", "Cz"])

    def test_values_are_drawn_as_float32(self):
        fig = self.keep(visualize.plot_signal([0.1, 0.2]))
        self.assertEqual(fig.axes[0].get_lines()[0].get_ydata().dtype, np.float32)


class TestPlotTopographic(_FigureCase):
    POSITIONS = [
        ("Fp1", (-0.3, 0.9)), ("Fp2", (0.3, 0.9)), ("F7", (-0.7, 0.6)),
        ("F3", (-0.35, 0.6)), ("Fz", (0.0, 0.6)), ("F4", (0.35, 0.6)),
        ("F8", (0.7, 0.6)), ("T3", (-0.9, 0.0)), ("C3", (-0.45, 0.0)),
        ("Cz", (0.0, 0.0)), ("C4", (0.45, 0.0)), ("T4", (0.9, 0.0)),
        ("T5", (-0.7, -0.6)), ("P3", (-0.35, -0.6)), ("Pz", (0.0, -0.6)),
        ("P4", (0.35, -0.6)), ("T6", (0.7, -0.6)), ("O1", (-0.3, -0.9)),
        ("O2", (0.3, -0.9)),
    ]

    def _scatter(self, fig):
        ax = fig.axes[0]
        self.assertEqual(len(ax.collections), 1)
        return ax, ax.collections[0]

    def test_full_montage(self):
        values = [float(i) for i in range(19)]
        fig = self.keep(visualize.plot_topographic(values))
        ax, sc = self._scatter(fig)
        np.testing.assert_allclose(sc.get_offsets(), [p for _, p in self.POSITIONS])
        np.testing.assert_allclose(sc.get_array(), values)
        self.assertEqual([t.get_text() for t in ax.texts], [n for n, _ in self.POSITIONS])
        self.assertEqual(ax.get_title(), "Topographic Map")

    def test_fewer_values_use_the_first_positions(self):
        fig = self.keep(visualize.plot_topographic([5.0, -5.0, 1.0]))
        ax, sc = self._scatter(fig)
        np.testing.assert_allclose(sc.get_offsets(), [(-0.3, 0.9), (0.3, 0.9), (-0.7, 0.6)])
        np.testing.assert_allclose(sc.get_array(), [5.0, -5.0, 1.0])
        self.assertEqual([t.get_text() for t in ax.texts], ["Fp1", "Fp2", "F7"])

    def test_extra_values_beyond_19_are_dropped(self):
        values = np.arange(25, dtype=np.float64)
        fig = self.keep(visualize.plot_topographic(values))
        _, sc = self._scatter(fig)
        self.assertEqual(len(sc.get_offsets()), 19)
        np.testing.assert_allclose(sc.get_array(), values[:19])

    def test_head_outline_limits_and_colorbar(self):
        fig = self.keep(visualize.plot_topographic([1.0, 2.0], title="Alpha"))
        ax = fig.axes[0]
        circles = [p for p in ax.patches if isinstance(p, self.plt.Circle)]
        self.assertEqual(len(circles), 1)
        self.assertEqual(circles[0].get_radius(), 1.0)
        self.assertEqual(tuple(circles[0].center), (0.0, 0.0))
        self.assertEqual(ax.get_xlim(), (-1.3, 1.3))
        self.assertEqual(ax.get_ylim(), (-1.3, 1.3))
        self.assertFalse(ax.axison)
        self.assertEqual(ax.get_title(), "Alpha")
        # The colorbar adds a second axes labelled with the unit.
        self.assertEqual(len(fig.axes), 2)
        self.assertEqual(fig.axes[1].get_ylabel(), "Amplitude (µV)")


class TestMatplotlibMissing(unittest.TestCase):
    """These run without matplotlib: a None entry makes the import fail."""

    def _without_matplotlib(self):
        return patch.dict(sys.modules, {"matplotlib": None, "matplotlib.pyplot": None})

    def test_plot_signal_explains_missing_matplotlib(self):
        with self._without_matplotlib():
            with self.assertRaisesRegex(ImportError, "Matplotlib required"):
                visualize.plot_signal([0.0, 1.0])

    def test_plot_topographic_explains_missing_matplotlib(self):
        with self._without_matplotlib():
            with self.assertRaisesRegex(ImportError, "Matplotlib required"):
                visualize.plot_topographic([0.0, 1.0])


if __name__ == "__main__":
    unittest.main()
