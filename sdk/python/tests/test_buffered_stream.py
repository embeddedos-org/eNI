"""Tests for BufferedStream.collect()/epoch() contents and NeuralStream.to_numpy()
(sdk/python/eni/stream.py).

test_stream.py already checks how many packets collect() and epoch() return
for explicit counts and durations, and test_stream_dataframe.py covers
to_dataframe(). This file checks what comes back: packet order and identity,
the default buffer size and sample rate, error propagation, and the array
to_numpy() builds, plus the path from the real synthetic ENIProvider through
BufferedStream into to_numpy().

NeuralStream.start() is not tested here: its pacing is changed by open PR
#528.

Like test_stream.py, load the modules straight from their files, because
`sdk/python/eni` collides by name with the root `eni` package. No native
library is involved.
"""
import importlib.util
import os
import unittest

import numpy as np

_SDK_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni")


def _load(name, filename):
    spec = importlib.util.spec_from_file_location(name, os.path.join(_SDK_DIR, filename))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


stream_mod = _load("eni_sdk_stream_buffered", "stream.py")
core_mod = _load("eni_sdk_core_buffered", "core.py")
BufferedStream = stream_mod.BufferedStream
NeuralStream = stream_mod.NeuralStream


class _FakeProvider:
    """Returns packets whose samples encode the poll number."""

    def __init__(self, channels=4, fail_on=None):
        self.polls = 0
        self.channels = channels
        self.fail_on = fail_on
        self.returned = []

    def poll(self):
        self.polls += 1
        if self.polls == self.fail_on:
            raise RuntimeError(f"poll {self.polls} failed")
        pkt = {
            "samples": [self.polls * 10.0 + ch for ch in range(self.channels)],
            "num_channels": self.channels,
            "timestamp": self.polls,
        }
        self.returned.append(pkt)
        return pkt


class TestBufferedStreamContents(unittest.TestCase):
    def test_packets_returned_in_poll_order_unchanged(self):
        provider = _FakeProvider()
        got = BufferedStream(provider, buffer_size=5).collect()
        self.assertEqual([p["timestamp"] for p in got], [1, 2, 3, 4, 5])
        for a, b in zip(got, provider.returned):
            self.assertIs(a, b)

    def test_default_buffer_size_is_256(self):
        provider = _FakeProvider(channels=1)
        self.assertEqual(len(BufferedStream(provider).collect()), 256)
        self.assertEqual(provider.polls, 256)

    def test_each_collect_starts_fresh(self):
        provider = _FakeProvider()
        bs = BufferedStream(provider, buffer_size=3)
        first = bs.collect()
        second = bs.collect()
        self.assertEqual([p["timestamp"] for p in first], [1, 2, 3])
        self.assertEqual([p["timestamp"] for p in second], [4, 5, 6])
        self.assertEqual(bs._buffer, [])  # collect() does not keep packets

    def test_explicit_count_ignores_buffer_size(self):
        provider = _FakeProvider()
        got = BufferedStream(provider, buffer_size=100).collect(2)
        self.assertEqual([p["timestamp"] for p in got], [1, 2])

    def test_provider_error_propagates(self):
        provider = _FakeProvider(fail_on=3)
        bs = BufferedStream(provider, buffer_size=5)
        with self.assertRaisesRegex(RuntimeError, "poll 3 failed"):
            bs.collect()
        self.assertEqual(provider.polls, 3)  # stops at the failing poll

    def test_epoch_default_sample_rate_is_256(self):
        provider = _FakeProvider(channels=1)
        self.assertEqual(len(BufferedStream(provider).epoch(250)), 64)

    def test_epoch_rounds_down(self):
        # 10 ms at 256 Hz is 2.56 samples -> 2; 999 ms at 1000 Hz -> 999.
        for duration_ms, rate, want in [(10, 256, 2), (999, 1000, 999), (12.5, 160, 2)]:
            with self.subTest(duration_ms=duration_ms, rate=rate):
                provider = _FakeProvider(channels=1)
                got = BufferedStream(provider, buffer_size=7).epoch(duration_ms, sample_rate=rate)
                self.assertEqual([p["timestamp"] for p in got], list(range(1, want + 1)))


class TestToNumpy(unittest.TestCase):
    def setUp(self):
        self.ns = NeuralStream(_FakeProvider())

    def test_shape_dtype_and_values(self):
        packets = [{"samples": [1.5, -2.0, 3.25]}, {"samples": [4.0, 5.0, 6.0]}]
        arr = self.ns.to_numpy(packets)
        self.assertEqual(arr.shape, (2, 3))
        self.assertEqual(arr.dtype, np.float32)
        np.testing.assert_array_equal(arr, [[1.5, -2.0, 3.25], [4.0, 5.0, 6.0]])

    def test_truncates_to_num_channels(self):
        packets = [{"samples": list(range(10))}, {"samples": list(range(10, 20))}]
        arr = self.ns.to_numpy(packets, num_channels=4)
        np.testing.assert_array_equal(arr, [[0, 1, 2, 3], [10, 11, 12, 13]])

    def test_default_num_channels_is_64(self):
        packets = [{"samples": [float(i) for i in range(70)]}]
        self.assertEqual(self.ns.to_numpy(packets).shape, (1, 64))

    def test_num_channels_boundary(self):
        packets = [{"samples": [1.0, 2.0, 3.0]}]
        self.assertEqual(self.ns.to_numpy(packets, num_channels=3).shape, (1, 3))
        self.assertEqual(self.ns.to_numpy(packets, num_channels=2).shape, (1, 2))
        # Asking for more channels than a packet has keeps what it has.
        self.assertEqual(self.ns.to_numpy(packets, num_channels=5).shape, (1, 3))

    def test_float32_rounding(self):
        arr = self.ns.to_numpy([{"samples": [0.1]}], num_channels=1)
        self.assertEqual(arr[0, 0], np.float32(0.1))

    def test_empty_packet_list(self):
        arr = self.ns.to_numpy([])
        self.assertEqual(arr.shape, (0,))
        self.assertEqual(arr.dtype, np.float32)

    def test_extra_packet_keys_are_ignored(self):
        packets = [{"samples": [1.0, 2.0], "timestamp": 99, "num_channels": 2}]
        np.testing.assert_array_equal(self.ns.to_numpy(packets), [[1.0, 2.0]])


class TestProviderToNumpyIntegration(unittest.TestCase):
    def test_fake_provider_buffer_to_array(self):
        provider = _FakeProvider(channels=4)
        packets = BufferedStream(provider, buffer_size=3).collect()
        arr = NeuralStream(provider).to_numpy(packets, num_channels=4)
        np.testing.assert_array_equal(
            arr, [[10, 11, 12, 13], [20, 21, 22, 23], [30, 31, 32, 33]])

    def test_synthetic_provider_epoch_to_array(self):
        with core_mod.ENIProvider("simulator") as provider:
            packets = BufferedStream(provider).epoch(31.25)  # 8 samples at 256 Hz
            arr = NeuralStream(provider).to_numpy(packets, num_channels=16)
        self.assertEqual(arr.shape, (8, 16))
        self.assertEqual(arr.dtype, np.float32)
        self.assertTrue(np.all(np.isfinite(arr)))
        np.testing.assert_array_equal(
            arr[3], np.asarray(packets[3]["samples"][:16], dtype=np.float32))


if __name__ == "__main__":
    unittest.main()
