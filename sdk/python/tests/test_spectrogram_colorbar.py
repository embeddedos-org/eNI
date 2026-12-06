"""Regression test for the spectrogram colorbar mappable (eNI issue #113).

`plot_spectrogram()` used to build its colorbar from `ax.images[0]`, but
`Axes.specgram()` draws through `imshow` only in some paths; in others
`ax.images` is empty and indexing it raised `IndexError`. The mappable the
colorbar needs is the fourth value `specgram()` returns, so that is what must
be passed.

This file lives in `sdk/python/tests/` because that is the directory the CI
"SDK tests" step collects (`python -m pytest sdk/python/tests/`). An earlier
version of this test sat in `sdk/python/eni/tests/`, which nothing collects,
so a reversion to `ax.images[0]` would have left CI green.

As in `test_band_power.py`, `sdk/python/eni` collides by name with the root
`eni` package, so the module is loaded straight from its file rather than
imported.

matplotlib is an optional extra (`pip install eni[viz]`) and is not installed
in CI, so the plotting library is stubbed rather than used for real. The stub
is installed with `patch.dict(sys.modules, ...)` around the single call that
needs it: `plot_spectrogram()` imports matplotlib *inside* the function, so
nothing has to be reloaded, and the modules are restored on the way out even
if the assertions fail.
"""
import importlib.util
import os
import sys
import unittest
from unittest.mock import MagicMock, patch

_SDK_VISUALIZE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "visualize.py",
)


def _load_sdk_visualize():
    spec = importlib.util.spec_from_file_location(
        "eni_sdk_visualize_for_test", _SDK_VISUALIZE,
    )
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class TestSpectrogramColorbar(unittest.TestCase):
    """The colorbar must use specgram()'s mappable, not ax.images[0]."""

    def _run_plot_spectrogram(self, images):
        """Call plot_spectrogram() against a stubbed matplotlib.

        *images* is what `ax.images` holds. Returns the stub pyplot module and
        the mappable `specgram()` handed back, so a caller can assert which of
        the two reached `colorbar()`.
        """
        visualize = _load_sdk_visualize()

        specgram_mappable = MagicMock(name="specgram_quadmesh")
        ax = MagicMock(name="ax")
        ax.specgram.return_value = (
            MagicMock(name="Pxx"),
            MagicMock(name="freqs"),
            MagicMock(name="bins"),
            specgram_mappable,
        )
        ax.images = images

        plt = MagicMock(name="pyplot")
        plt.subplots.return_value = (MagicMock(name="fig"), ax)

        matplotlib = MagicMock(name="matplotlib")
        matplotlib.pyplot = plt

        numpy = MagicMock(name="numpy")
        numpy.array.side_effect = lambda samples, dtype=None: samples

        stubs = {
            "matplotlib": matplotlib,
            "matplotlib.pyplot": plt,
            "numpy": numpy,
        }
        with patch.dict(sys.modules, stubs):
            visualize.plot_spectrogram([0.0] * 1024, sample_rate=256)

        return plt, specgram_mappable

    def test_colorbar_receives_specgram_mappable(self):
        # ax.images empty is the case that used to raise IndexError.
        plt, specgram_mappable = self._run_plot_spectrogram(images=[])

        plt.colorbar.assert_called_once()
        self.assertIs(
            plt.colorbar.call_args[0][0],
            specgram_mappable,
            "colorbar must receive the mappable returned by specgram()",
        )

    def test_colorbar_ignores_ax_images(self):
        # With ax.images populated, the old code passed ax.images[0] and still
        # "worked", so the empty-list case alone does not prove which value is
        # used. This one fails against ax.images[0] with a clear mismatch.
        stray = MagicMock(name="stray_image")
        plt, specgram_mappable = self._run_plot_spectrogram(images=[stray])

        plt.colorbar.assert_called_once()
        mappable = plt.colorbar.call_args[0][0]
        self.assertIsNot(mappable, stray, "colorbar must not use ax.images[0]")
        self.assertIs(mappable, specgram_mappable)

    def test_restores_real_modules(self):
        # patch.dict must leave sys.modules as it found it, so no later test
        # (or any concurrent caller) sees the stub.
        before = {k: sys.modules.get(k) for k in ("matplotlib", "matplotlib.pyplot", "numpy")}
        self._run_plot_spectrogram(images=[])
        after = {k: sys.modules.get(k) for k in ("matplotlib", "matplotlib.pyplot", "numpy")}
        self.assertEqual(before, after)


if __name__ == "__main__":
    unittest.main()
