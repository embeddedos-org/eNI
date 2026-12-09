"""Regression tests for BufferedStream sample counts (sdk/python/eni/stream.py).

`collect(0)` must collect nothing: only `num_samples=None` means "use
buffer_size". `epoch()` passes 0 when the duration is shorter than one
sample period, and used to get a whole buffer back instead.

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package.
"""
import importlib.util
import os
import unittest

_SDK_STREAM = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "stream.py",
)


def _load_stream():
    spec = importlib.util.spec_from_file_location("eni_sdk_stream", _SDK_STREAM)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class _CountingProvider:
    """Returns numbered packets and counts poll() calls."""

    def __init__(self):
        self.polls = 0

    def poll(self):
        self.polls += 1
        return {"samples": [float(self.polls)], "timestamp": self.polls}


class TestBufferedStreamCounts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stream_mod = _load_stream()

    def _stream(self, buffer_size=256):
        provider = _CountingProvider()
        return self.stream_mod.BufferedStream(provider, buffer_size=buffer_size), provider

    def test_collect_default_uses_buffer_size(self):
        stream, provider = self._stream(buffer_size=16)
        self.assertEqual(len(stream.collect()), 16)
        self.assertEqual(provider.polls, 16)

    def test_collect_zero_collects_nothing(self):
        stream, provider = self._stream(buffer_size=16)
        self.assertEqual(stream.collect(0), [])
        self.assertEqual(provider.polls, 0)

    def test_collect_explicit_count(self):
        for n in (1, 5, 16, 40):
            stream, provider = self._stream(buffer_size=16)
            self.assertEqual(len(stream.collect(n)), n)
            self.assertEqual(provider.polls, n)

    def test_epoch_matches_duration(self):
        # (duration_ms, sample_rate) -> int(duration_ms * sample_rate / 1000)
        cases = [
            (1, 256, 0),      # shorter than one sample period
            (3, 256, 0),
            (4, 256, 1),
            (500, 256, 128),
            (1000, 256, 256),
            (2000, 250, 500),
            (0, 256, 0),
        ]
        for duration_ms, rate, want in cases:
            with self.subTest(duration_ms=duration_ms, sample_rate=rate):
                stream, provider = self._stream(buffer_size=256)
                got = stream.epoch(duration_ms, sample_rate=rate)
                self.assertEqual(len(got), want)
                self.assertEqual(provider.polls, want)


if __name__ == "__main__":
    unittest.main()
