"""Tests for DSPPipeline construction, process() and compute_psd() (sdk/python/eni/core.py).

compute_band_power()'s binning is covered by test_band_power.py and is not
repeated here; it is only used below to check that process() wires it to
compute_psd().

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package. Everything
here is pure Python and numpy: no native library is involved.
"""
import importlib.util
import os
import unittest

import numpy as np

_SDK_CORE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "core.py",
)


def _load_sdk_core():
    spec = importlib.util.spec_from_file_location("eni_sdk_core_dsp_pipeline", _SDK_CORE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


sdk_core = _load_sdk_core()
DSPPipeline = sdk_core.DSPPipeline
ENIError = sdk_core.ENIError


def _sine(freq, amp, n, sample_rate):
    t = np.arange(n) / sample_rate
    return amp * np.sin(2.0 * np.pi * freq * t)


class TestConstruction(unittest.TestCase):
    def test_defaults(self):
        p = DSPPipeline()
        self.assertEqual(p.sample_rate, 256)
        self.assertEqual(p.fft_size, 256)
        self.assertEqual(p.channels, 64)
        self.assertFalse(p._initialized)

    def test_fft_size_clamp_boundary(self):
        # ENI_DSP_MAX_FFT_SIZE (512) itself is kept; one above is clamped;
        # smaller sizes pass through unchanged.
        self.assertEqual(sdk_core.ENI_DSP_MAX_FFT_SIZE, 512)
        self.assertEqual(DSPPipeline(fft_size=512).fft_size, 512)
        self.assertEqual(DSPPipeline(fft_size=513).fft_size, 512)
        self.assertEqual(DSPPipeline(fft_size=64).fft_size, 64)

    def test_init_returns_self_and_marks_initialized(self):
        p = DSPPipeline()
        self.assertIs(p.init(), p)
        self.assertTrue(p._initialized)
        # init() is idempotent.
        self.assertIs(p.init(), p)
        self.assertTrue(p._initialized)


class TestProcess(unittest.TestCase):
    def test_process_before_init_does_not_compute(self):
        p = DSPPipeline()
        with self.assertRaisesRegex(ENIError, "not initialized"):
            p.process([1.0] * 256)

    def test_process_returns_psd_band_power_and_features(self):
        p = DSPPipeline(sample_rate=256, fft_size=256, channels=8).init()
        samples = _sine(10.0, 5.0, 512, 256).tolist()
        out = p.process(samples)

        self.assertEqual(set(out), {"psd", "band_power", "features"})
        psd = p.compute_psd(samples)
        self.assertEqual(out["psd"], psd)
        self.assertEqual(out["band_power"], p.compute_band_power(psd))
        self.assertEqual(out["features"], samples[:8])

    def test_process_integration_alpha_dominates_for_10hz(self):
        # compute_psd -> compute_band_power end to end through process().
        p = DSPPipeline(sample_rate=256, fft_size=256).init()
        out = p.process(_sine(10.0, 5.0, 1024, 256).tolist())
        bp = out["band_power"]
        self.assertEqual(max(bp, key=bp.get), "alpha")
        self.assertGreater(bp["alpha"], 0.9 * sum(bp.values()))

    def test_features_truncated_at_channels_boundary(self):
        p = DSPPipeline(channels=4).init()
        # len == channels: a slice of the same length.
        self.assertEqual(p.process([1.0, 2.0, 3.0, 4.0])["features"], [1.0, 2.0, 3.0, 4.0])
        # len == channels + 1: the extra sample is dropped.
        self.assertEqual(
            p.process([1.0, 2.0, 3.0, 4.0, 5.0])["features"], [1.0, 2.0, 3.0, 4.0],
        )

    def test_features_shorter_than_channels_returned_as_is(self):
        p = DSPPipeline(channels=4).init()
        samples = [1.0, 2.0, 3.0]
        self.assertIs(p.process(samples)["features"], samples)

    def test_process_empty_input(self):
        p = DSPPipeline(fft_size=16).init()
        out = p.process([])
        self.assertEqual(out["features"], [])
        self.assertEqual(out["psd"], [0.0] * 8)
        self.assertEqual(sum(out["band_power"].values()), 0.0)


class TestComputePsd(unittest.TestCase):
    def test_length_and_type(self):
        for fft_size, want in [(16, 8), (256, 128), (512, 256), (1024, 256)]:
            with self.subTest(fft_size=fft_size):
                psd = DSPPipeline(fft_size=fft_size).compute_psd([0.5] * 2048)
                self.assertIsInstance(psd, list)
                self.assertEqual(len(psd), want)
                self.assertTrue(all(isinstance(v, float) for v in psd))

    def test_zero_signal_gives_zero_psd(self):
        self.assertEqual(DSPPipeline(fft_size=32).compute_psd([0.0] * 100), [0.0] * 16)

    def test_list_tuple_and_array_inputs_agree(self):
        p = DSPPipeline(fft_size=32)
        x = _sine(10.0, 2.0, 100, 256)
        ref = p.compute_psd(x)
        self.assertEqual(p.compute_psd(x.tolist()), ref)
        self.assertEqual(p.compute_psd(tuple(x.tolist())), ref)

    def test_dc_bin_is_not_doubled(self):
        """Constant 1.0 over one segment: psd[0] = sum(w)^2 / (fs * sum(w^2)).

        Only bins 1.. are doubled for the one-sided spectrum.
        """
        n, fs = 16, 256
        w = np.hanning(n)
        psd = DSPPipeline(sample_rate=fs, fft_size=n).compute_psd([1.0] * n)
        expected_dc = np.sum(w) ** 2 / (fs * np.sum(w ** 2))
        self.assertAlmostEqual(psd[0], expected_dc, places=12)

    def test_non_dc_bins_are_doubled(self):
        """A bin-centred cosine over one segment, checked against the formula.

        |rfft(x*w)[k]|^2 / (fs * sum(w^2)), times 2 for k >= 1.
        """
        n, fs, k = 16, 256, 3
        w = np.hanning(n)
        x = np.cos(2.0 * np.pi * k * np.arange(n) / n)
        spec = np.abs(np.fft.rfft(x * w)[: n // 2]) ** 2 / (fs * np.sum(w ** 2))
        psd = DSPPipeline(sample_rate=fs, fft_size=n).compute_psd(x)
        self.assertAlmostEqual(psd[0], spec[0], places=12)
        for i in range(1, n // 2):
            self.assertAlmostEqual(psd[i], 2.0 * spec[i], places=12)

    def test_psd_scales_inversely_with_sample_rate(self):
        x = _sine(10.0, 3.0, 300, 256)
        a = np.asarray(DSPPipeline(sample_rate=256, fft_size=64).compute_psd(x))
        b = np.asarray(DSPPipeline(sample_rate=128, fft_size=64).compute_psd(x))
        np.testing.assert_allclose(b, 2.0 * a, rtol=1e-12)

    def test_short_signal_is_zero_padded(self):
        p = DSPPipeline(fft_size=32)
        x = [1.0, -2.0, 3.0, 0.5, 4.0]
        self.assertEqual(p.compute_psd(x), p.compute_psd(x + [0.0] * 27))

    def test_segments_overlap_by_half_and_are_averaged(self):
        """n = 2*N, 50% overlap -> segments at 0, N/2, N: three of them.

        With energy only in samples [0, N/2), only the first segment sees
        it, so the result is that segment's spectrum divided by 3.
        """
        n_fft = 16
        p = DSPPipeline(sample_rate=256, fft_size=n_fft)
        burst = [1.0, -1.0, 2.0, 0.5, -0.5, 3.0, -2.0, 1.5]  # N/2 samples
        x = burst + [0.0] * (2 * n_fft - len(burst))
        single = np.asarray(p.compute_psd(burst + [0.0] * (n_fft - len(burst))))
        np.testing.assert_allclose(p.compute_psd(x), single / 3.0, rtol=1e-12, atol=0)

    def test_energy_in_second_segment_only_is_seen(self):
        """Energy in [N/2, N) appears in segments 0 and 1 (overlap), not 2."""
        n_fft = 16
        p = DSPPipeline(sample_rate=256, fft_size=n_fft)
        burst = [1.0, -1.0, 2.0, 0.5, -0.5, 3.0, -2.0, 1.5]
        x = [0.0] * 8 + burst + [0.0] * 16
        seg0 = np.asarray(p.compute_psd([0.0] * 8 + burst))
        seg1 = np.asarray(p.compute_psd(burst + [0.0] * 8))
        np.testing.assert_allclose(p.compute_psd(x), (seg0 + seg1) / 3.0, rtol=1e-12, atol=0)

    def test_incomplete_trailing_segment_is_ignored(self):
        """n = N + 3 is still one segment: the 3 extra samples are dropped."""
        p = DSPPipeline(fft_size=16)
        x = _sine(20.0, 1.0, 16, 256).tolist()
        self.assertEqual(p.compute_psd(x + [9.0, -9.0, 9.0]), p.compute_psd(x))

    def test_peak_at_sine_frequency(self):
        fs, n_fft = 256, 256  # 1 Hz bins
        for freq in (2.0, 10.0, 20.0, 40.0):
            with self.subTest(freq=freq):
                psd = DSPPipeline(sample_rate=fs, fft_size=n_fft).compute_psd(
                    _sine(freq, 1.0, 2048, fs))
                self.assertEqual(int(np.argmax(psd)), int(freq))

    def test_total_power_matches_signal_variance(self):
        """sum(psd) * df ~= mean(x^2) = A^2 / 2 for a sine (Parseval, Hann-normalised)."""
        fs, n_fft, amp = 256, 256, 3.0
        psd = DSPPipeline(sample_rate=fs, fft_size=n_fft).compute_psd(
            _sine(10.0, amp, 4096, fs))
        total = sum(psd) * fs / n_fft
        self.assertAlmostEqual(total, amp ** 2 / 2.0, delta=0.01 * amp ** 2 / 2.0)


if __name__ == "__main__":
    unittest.main()
