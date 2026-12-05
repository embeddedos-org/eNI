"""Test that plot_spectrogram passes the specgram mappable to colorbar."""

import importlib
import sys
import unittest
from unittest.mock import MagicMock


class TestSpectrogramColorbar(unittest.TestCase):
    """Verify colorbar receives the QuadMesh from specgram, not ax.images[0]."""

    def test_colorbar_receives_specgram_mappable(self):
        """The 4th return value of ax.specgram() must be passed to plt.colorbar()."""
        import numpy as np

        sentinel_im = MagicMock(name="specgram_quadmesh")
        mock_ax = MagicMock()
        mock_ax.specgram.return_value = (
            MagicMock(name="Pxx"),
            MagicMock(name="freqs"),
            MagicMock(name="bins"),
            sentinel_im,
        )
        mock_ax.images = []

        mock_fig = MagicMock()
        mock_plt = MagicMock()
        mock_plt.subplots.return_value = (mock_fig, mock_ax)

        mock_mpl = MagicMock()
        mock_mpl.pyplot = mock_plt

        saved = {}
        for key in ("matplotlib", "matplotlib.pyplot"):
            saved[key] = sys.modules.get(key)

        sys.modules["matplotlib"] = mock_mpl
        sys.modules["matplotlib.pyplot"] = mock_plt

        try:
            from eni import visualize
            importlib.reload(visualize)

            samples = np.random.randn(1024).tolist()
            visualize.plot_spectrogram(samples, sample_rate=256)

            mock_plt.colorbar.assert_called_once()
            actual_mappable = mock_plt.colorbar.call_args[0][0]
            self.assertIs(actual_mappable, sentinel_im,
                          "colorbar must receive the QuadMesh from specgram, "
                          "not ax.images[0]")
        finally:
            for key, val in saved.items():
                if val is None:
                    sys.modules.pop(key, None)
                else:
                    sys.modules[key] = val
            from eni import visualize as _v
            importlib.reload(_v)


if __name__ == "__main__":
    unittest.main()
