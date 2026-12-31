"""Regression tests for BufferedStream counts and the NeuralStream rate
(sdk/python/eni/stream.py).

`collect(0)` must collect nothing: only `num_samples=None` means "use
buffer_size". `epoch()` passes 0 when the duration is shorter than one
sample period, and used to get a whole buffer back instead.

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package.
"""
import asyncio
import importlib.util
import os
import unittest
from unittest import mock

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


class TestNeuralStreamRate(unittest.TestCase):
    def test_slow_poll_and_consumer_do_not_lower_the_rate(self):
        stream_mod = _load_stream()
        clock = [0.0]

        class SlowProvider:
            def poll(self):
                clock[0] += 0.002
                return {"samples": [0.0]}

        async def fake_sleep(delay):
            clock[0] += delay + 0.001  # a real sleep always overshoots

        async def take(count):
            stream = stream_mod.NeuralStream(SlowProvider(), sample_rate=100)
            async for _ in stream.start():
                clock[0] += 0.003  # the consumer's own work
                count -= 1
                if count == 0:
                    stream.stop()

        with mock.patch.object(stream_mod.time, "perf_counter", lambda: clock[0]), \
             mock.patch.object(stream_mod.asyncio, "sleep", fake_sleep):
            asyncio.run(take(100))
        # 100 packets at 100 Hz take one second, not 1.6 s.
        self.assertAlmostEqual(clock[0], 1.0, delta=0.02)


if __name__ == "__main__":
    unittest.main()
