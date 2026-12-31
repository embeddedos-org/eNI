"""Tests for sdk/python/eni/visualize.py: plot_signal, plot_spectrogram,
plot_topographic and the missing-matplotlib error of every plot function.

test_visualize_psd_freqs.py already covers plot_psd()'s band shading, and
that test is what pulls this module into the ``tests/`` coverage run
(--cov=. with fail_under=85 in .coveragerc). The other three plot
functions were untested there, so most of the module counted against the
gate while nothing checked the values it draws: the time axis, the 1-D
reshape, which channel labels survive when ``channels`` and the data
disagree on the count, and the electrode positions / 19-electrode cap of
the topographic map (eNI#798; the same gap is #718 from the SDK side).

matplotlib is an optional extra and is not installed in CI, so pyplot is
stubbed and the assertions are on the exact arrays, labels and positions
handed to it. numpy is real, so the reshape, arange and slicing behave as
they do for users -- the same pattern as the plot_psd test.
"""
import importlib.util
import os
import sys
import unittest
from unittest.mock import MagicMock, patch

import numpy as np

_SDK_VISUALIZE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "sdk", "python", "eni", "visualize.py",
)


def _load_visualize():
    spec = importlib.util.spec_from_file_location(
        "eni_sdk_visualize_plots_for_test", _SDK_VISUALIZE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


visualize = _load_visualize()


def _stub_pyplot(axes):
    """A pyplot stub whose subplots() returns (fig, axes)."""
    plt = MagicMock(name="pyplot")
    fig = MagicMock(name="fig")
    plt.subplots.return_value = (fig, axes)
    matplotlib = MagicMock(name="matplotlib")
    matplotlib.pyplot = plt
    return fig, plt, {"matplotlib": matplotlib, "matplotlib.pyplot": plt}


class TestPlotSignal(unittest.TestCase):
    def test_1d_input_is_one_channel_on_a_sample_rate_time_axis(self):
        ax = MagicMock(name="ax")
        fig, plt, stubs = _stub_pyplot(ax)  # single axes, not a list
        with patch.dict(sys.modules, stubs):
            out = visualize.plot_signal([0.0, 1.0, 2.0, 3.0], sample_rate=2)

        self.assertIs(out, fig)
        plt.subplots.assert_called_once_with(
            1, 1, figsize=(12, 2), sharex=True)
        # t = arange(4) / 2 seconds; the 1-D row is plotted as float32.
        (t, row), kwargs = ax.plot.call_args
        np.testing.assert_allclose(t, [0.0, 0.5, 1.0, 1.5])
        np.testing.assert_allclose(row, [0.0, 1.0, 2.0, 3.0])
        self.assertEqual(row.dtype, np.float32)
        self.assertEqual(kwargs, {"linewidth": 0.5})
        ax.set_ylabel.assert_called_once_with("Ch 0")
        ax.grid.assert_called_once_with(True, alpha=0.3)
        ax.set_xlabel.assert_called_once_with("Time (s)")
        fig.suptitle.assert_called_once_with("Neural Signal")
        plt.tight_layout.assert_called_once_with()

    def test_each_channel_gets_its_own_row_and_default_label(self):
        axes = [MagicMock(name="ax0"), MagicMock(name="ax1")]
        fig, plt, stubs = _stub_pyplot(axes)
        data = [[1.0, 2.0], [3.0, 4.0]]
        with patch.dict(sys.modules, stubs):
            visualize.plot_signal(data, sample_rate=256, title="EEG")

        plt.subplots.assert_called_once_with(
            2, 1, figsize=(12, 4), sharex=True)
        for i, ax in enumerate(axes):
            (t, row), _ = ax.plot.call_args
            np.testing.assert_allclose(t, [0.0, 1.0 / 256])
            np.testing.assert_allclose(row, data[i])
            ax.set_ylabel.assert_called_once_with("Ch %d" % i)
        # Only the bottom row is labelled with the time axis.
        axes[0].set_xlabel.assert_not_called()
        axes[1].set_xlabel.assert_called_once_with("Time (s)")
        fig.suptitle.assert_called_once_with("EEG")

    def test_fewer_channel_names_than_rows_plots_only_named_rows(self):
        axes = [MagicMock(name="ax0"), MagicMock(name="ax1")]
        _, plt, stubs = _stub_pyplot(axes)
        data = [[1.0], [2.0], [3.0]]  # 3 rows of data, 2 names
        with patch.dict(sys.modules, stubs):
            visualize.plot_signal(data, channels=["Fp1", "Fp2"])

        plt.subplots.assert_called_once_with(
            2, 1, figsize=(12, 4), sharex=True)
        self.assertEqual(
            [ax.set_ylabel.call_args.args[0] for ax in axes], ["Fp1", "Fp2"])
        np.testing.assert_allclose(axes[1].plot.call_args.args[1], [2.0])

    def test_more_channel_names_than_rows_is_capped_at_the_data(self):
        axes = [MagicMock(name="ax0"), MagicMock(name="ax1")]
        _, plt, stubs = _stub_pyplot(axes)
        with patch.dict(sys.modules, stubs):
            visualize.plot_signal(
                [[1.0], [2.0]],
                channels=["Fp1", "Fp2", "F7", "F3", "Fz"])

        plt.subplots.assert_called_once_with(
            2, 1, figsize=(12, 4), sharex=True)
        self.assertEqual(
            [ax.set_ylabel.call_args.args[0] for ax in axes], ["Fp1", "Fp2"])


class TestPlotSpectrogram(unittest.TestCase):
    def test_specgram_parameters_labels_and_colorbar(self):
        ax = MagicMock(name="ax")
        mappable = MagicMock(name="specgram_mappable")
        ax.specgram.return_value = (
            MagicMock(name="Pxx"), MagicMock(name="freqs"),
            MagicMock(name="bins"), mappable)
        fig, plt, stubs = _stub_pyplot(ax)
        samples = [float(i) for i in range(512)]
        with patch.dict(sys.modules, stubs):
            out = visualize.plot_spectrogram(
                samples, sample_rate=128, title="Spec")

        self.assertIs(out, fig)
        plt.subplots.assert_called_once_with(figsize=(10, 4))
        (data,), kwargs = ax.specgram.call_args
        np.testing.assert_allclose(data, samples)
        self.assertEqual(data.dtype, np.float32)
        self.assertEqual(kwargs, {"NFFT": 256, "Fs": 128,
                                  "noverlap": 128, "cmap": "viridis"})
        ax.set_xlabel.assert_called_once_with("Time (s)")
        ax.set_ylabel.assert_called_once_with("Frequency (Hz)")
        ax.set_title.assert_called_once_with("Spec")
        # The colorbar mappable is specgram()'s fourth return value.
        plt.colorbar.assert_called_once_with(mappable, ax=ax, label="Power (dB)")
        plt.tight_layout.assert_called_once_with()


class TestPlotTopographic(unittest.TestCase):
    # First electrodes of the 10-20 layout, in the order the module uses.
    POSITIONS = [("Fp1", -0.3, 0.9), ("Fp2", 0.3, 0.9), ("F7", -0.7, 0.6)]

    def test_positions_values_labels_and_head_outline(self):
        ax = MagicMock(name="ax")
        scatter = MagicMock(name="scatter")
        ax.scatter.return_value = scatter
        fig, plt, stubs = _stub_pyplot(ax)
        values = [10.0, -5.0, 2.5]
        with patch.dict(sys.modules, stubs):
            out = visualize.plot_topographic(values, title="Topo")

        self.assertIs(out, fig)
        plt.subplots.assert_called_once_with(figsize=(6, 6))
        (xs, ys), kwargs = ax.scatter.call_args
        self.assertEqual(xs, [p[1] for p in self.POSITIONS])
        self.assertEqual(ys, [p[2] for p in self.POSITIONS])
        self.assertEqual(kwargs, {"c": values, "cmap": "RdBu_r", "s": 200,
                                  "edgecolors": "black"})
        self.assertEqual(
            [c.args for c in ax.annotate.call_args_list],
            [(name, (x, y)) for name, x, y in self.POSITIONS])
        for call in ax.annotate.call_args_list:
            self.assertEqual(call.kwargs,
                             {"ha": "center", "va": "center", "fontsize": 7})
        plt.Circle.assert_called_once_with((0, 0), 1.0, fill=False, linewidth=2)
        ax.add_patch.assert_called_once_with(plt.Circle.return_value)
        ax.set_xlim.assert_called_once_with(-1.3, 1.3)
        ax.set_ylim.assert_called_once_with(-1.3, 1.3)
        ax.set_aspect.assert_called_once_with("equal")
        ax.set_title.assert_called_once_with("Topo")
        ax.axis.assert_called_once_with("off")
        plt.colorbar.assert_called_once_with(
            scatter, ax=ax, label="Amplitude (µV)")
        plt.tight_layout.assert_called_once_with()

    def test_values_beyond_the_19_electrodes_are_dropped(self):
        ax = MagicMock(name="ax")
        _, plt, stubs = _stub_pyplot(ax)
        values = [float(i) for i in range(25)]
        with patch.dict(sys.modules, stubs):
            visualize.plot_topographic(values)

        (xs, ys), kwargs = ax.scatter.call_args
        self.assertEqual(len(xs), 19)
        self.assertEqual(len(ys), 19)
        self.assertEqual(kwargs["c"], values[:19])
        names = [c.args[0] for c in ax.annotate.call_args_list]
        self.assertEqual(len(names), 19)
        self.assertEqual(names[0], "Fp1")
        self.assertEqual(names[-1], "O2")
        # O2 sits at (0.3, -0.9) in the layout.
        self.assertEqual(ax.annotate.call_args_list[-1].args[1], (0.3, -0.9))

    def test_no_values_still_draws_the_head(self):
        ax = MagicMock(name="ax")
        _, plt, stubs = _stub_pyplot(ax)
        with patch.dict(sys.modules, stubs):
            visualize.plot_topographic([])

        (xs, ys), kwargs = ax.scatter.call_args
        self.assertEqual((xs, ys, kwargs["c"]), ([], [], []))
        ax.annotate.assert_not_called()
        ax.add_patch.assert_called_once_with(plt.Circle.return_value)


class TestMissingMatplotlib(unittest.TestCase):
    """Without matplotlib every plot function raises the documented
    ImportError instead of leaking the raw ModuleNotFoundError."""

    def test_each_plot_function_names_the_missing_package(self):
        calls = [
            ("plot_signal", lambda: visualize.plot_signal([0.0, 1.0])),
            ("plot_psd", lambda: visualize.plot_psd([1.0, 2.0])),
            ("plot_spectrogram", lambda: visualize.plot_spectrogram([0.0])),
            ("plot_topographic", lambda: visualize.plot_topographic([1.0])),
        ]
        # None in sys.modules makes the import fail deterministically,
        # whether or not matplotlib happens to be installed here.
        stubs = {"matplotlib": None, "matplotlib.pyplot": None}
        for name, call in calls:
            with self.subTest(function=name):
                with patch.dict(sys.modules, stubs):
                    with self.assertRaisesRegex(
                            ImportError, "Matplotlib required"):
                        call()


if __name__ == "__main__":
    unittest.main()
