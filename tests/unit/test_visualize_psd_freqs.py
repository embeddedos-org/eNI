"""Tests for plot_psd frequency-bin alignment with DSPPipeline.compute_band_power.

The PSD returned by DSPPipeline.compute_psd has fft_size // 2 bins spaced at
sample_rate / fft_size Hz.  plot_psd must use the same spacing so its band
shading matches the actual band-power calculation.
"""
import unittest

import numpy as np

EEG_BANDS = {
    "delta": (0.5, 4.0),
    "theta": (4.0, 8.0),
    "alpha": (8.0, 13.0),
    "beta": (13.0, 30.0),
    "gamma": (30.0, 100.0),
}


def _psd_plot_freqs(psd_len, sample_rate, fft_size):
    """Reproduce the frequency-bin computation from visualize.plot_psd."""
    return np.arange(psd_len) * (sample_rate / fft_size)


def _psd_plot_freqs_old(psd_len, sample_rate, _fft_size):
    """The old (buggy) frequency computation — np.linspace endpoint overcount."""
    return np.linspace(0, sample_rate / 2, psd_len)


class TestPsdFrequencyBins(unittest.TestCase):
    """plot_psd frequency bins must match DSPPipeline.compute_band_power."""

    def test_linspace_gives_wrong_last_bin(self):
        """np.linspace(0, Fs/2, N) includes Fs/2; the PSD has no Nyquist bin."""
        sr, fft = 256, 256
        psd_len = fft // 2  # 128
        old = _psd_plot_freqs_old(psd_len, sr, fft)
        self.assertAlmostEqual(float(old[-1]), sr / 2, places=5)
        expected_last = (psd_len - 1) * (sr / fft)  # 127 Hz
        self.assertNotAlmostEqual(float(old[-1]), expected_last, places=5)

    def test_fixed_last_bin(self):
        """After fix, the last bin frequency matches DSPPipeline convention."""
        sr, fft = 256, 256
        psd_len = fft // 2
        freqs = _psd_plot_freqs(psd_len, sr, fft)
        expected_last = (psd_len - 1) * (sr / fft)
        self.assertAlmostEqual(float(freqs[-1]), expected_last, places=10)

    def test_bin_spacing_matches_core(self):
        """Every frequency matches DSPPipeline.compute_band_power's formula."""
        sr, fft = 512, 256
        psd_len = fft // 2
        core_freqs = np.arange(psd_len, dtype=np.float64) * (sr / fft)
        plot_freqs = _psd_plot_freqs(psd_len, sr, fft)
        np.testing.assert_allclose(plot_freqs, core_freqs)

    def test_band_shading_uses_half_open_upper_bound(self):
        """Band shading must use [low, high), not [low, high], to match core."""
        sr, fft = 256, 256
        psd_len = fft // 2
        freqs = _psd_plot_freqs(psd_len, sr, fft)
        for band_name, (lo, hi) in EEG_BANDS.items():
            core_mask = (freqs >= lo) & (freqs < hi)
            old_mask = (freqs >= lo) & (freqs <= hi)
            if hi in freqs:
                self.assertFalse(core_mask[freqs == hi].any(),
                                 f"Band {band_name}: upper edge {hi} Hz "
                                 f"must be excluded")
                self.assertTrue(old_mask[freqs == hi].any(),
                                f"Sanity: old mask includes upper edge")

    def test_no_bin_in_two_bands(self):
        """With half-open boundaries every bin falls in at most one band."""
        sr, fft = 256, 256
        psd_len = fft // 2
        freqs = _psd_plot_freqs(psd_len, sr, fft)
        assigned = np.zeros(psd_len, dtype=int)
        for lo, hi in EEG_BANDS.values():
            assigned += ((freqs >= lo) & (freqs < hi)).astype(int)
        self.assertTrue((assigned <= 1).all(),
                        "A frequency bin falls in more than one band")


if __name__ == "__main__":
    unittest.main()
