"""Regression tests for NeuralStream.to_dataframe column handling (eNI issue #111).

`to_dataframe()` generated column names from the `num_channels` argument, but
`to_numpy()` truncates each packet to the samples it actually has. When a packet
carried fewer samples than `num_channels`, pandas was handed more column names
than the array had columns and raised ValueError. The names must come from the
real array width.

This file lives in `sdk/python/tests/` on purpose: CI runs exactly
`pytest tests/` and `pytest sdk/python/tests/`, so a test placed anywhere else
(`sdk/python/eni/tests/`, for instance) is never collected and cannot fail when
the bug returns.

`sdk/python/eni` collides by name with the root `eni` package, which has no
`stream` module, so `from eni.stream import ...` does not reach the SDK copy
under test. Load the module straight from its file, as test_band_power.py does.
"""
import importlib.util
import os
import unittest

import pytest

# pandas is an optional extra for the SDK. The CI SDK step installs it so these
# tests really execute; the guard only keeps local collection working without it.
pd = pytest.importorskip("pandas")

_SDK_STREAM = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "stream.py",
)


def _load_sdk_stream():
    spec = importlib.util.spec_from_file_location("eni_sdk_stream_for_test", _SDK_STREAM)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


NeuralStream = _load_sdk_stream().NeuralStream


class DummyProvider:
    def poll(self):
        return {}


def _make_packets(num_packets, samples_per_packet):
    """Create packets with a given number of samples per packet."""
    return [
        {"samples": list(range(samples_per_packet)), "timestamp": float(i)}
        for i in range(num_packets)
    ]


class TestToDataframeColumnCount(unittest.TestCase):
    """to_dataframe must follow the real array width, not num_channels."""

    def test_fewer_samples_than_num_channels(self):
        """8 samples with num_channels=64 yields 8 channel columns, not ValueError."""
        stream = NeuralStream(DummyProvider())
        df = stream.to_dataframe(_make_packets(3, samples_per_packet=8), num_channels=64)
        # Assert the complete column list: a prefix check would not notice an
        # extra channel column appended after the expected names.
        self.assertEqual(
            list(df.columns), [f"ch_{i}" for i in range(8)] + ["timestamp"],
        )
        self.assertEqual(len(df), 3)

    def test_exact_channel_count(self):
        """Packets with exactly num_channels samples are unaffected."""
        stream = NeuralStream(DummyProvider())
        df = stream.to_dataframe(_make_packets(2, samples_per_packet=4), num_channels=4)
        self.assertEqual(
            list(df.columns), [f"ch_{i}" for i in range(4)] + ["timestamp"],
        )
        self.assertEqual(len(df), 2)

    def test_custom_channel_names_fewer_samples(self):
        """Custom channel_names are sliced to the real data width."""
        stream = NeuralStream(DummyProvider())
        names = [f"eeg_{i}" for i in range(64)]
        df = stream.to_dataframe(
            _make_packets(2, samples_per_packet=3), num_channels=64, channel_names=names,
        )
        self.assertEqual(
            list(df.columns), ["eeg_0", "eeg_1", "eeg_2", "timestamp"],
        )
        self.assertEqual(len(df), 2)

    def test_no_packets_returns_empty_frame(self):
        """An empty packet list must not leak an IndexError from data.shape[1].

        to_numpy([]) returns a 1-D array, so reading shape[1] raised
        IndexError. Deriving the width from a 1-D array is the edge of the
        same bug, so it is pinned here rather than left to a caller.
        """
        stream = NeuralStream(DummyProvider())
        df = stream.to_dataframe([], num_channels=64)
        self.assertEqual(list(df.columns), ["timestamp"])
        self.assertEqual(len(df), 0)

    def test_packets_with_no_samples_have_no_channel_columns(self):
        """Packets carrying zero samples give a timestamp-only frame."""
        stream = NeuralStream(DummyProvider())
        packets = [{"samples": [], "timestamp": 1.5}, {"samples": [], "timestamp": 2.5}]
        df = stream.to_dataframe(packets, num_channels=64)
        self.assertEqual(list(df.columns), ["timestamp"])
        self.assertEqual(list(df["timestamp"]), [1.5, 2.5])


if __name__ == "__main__":
    unittest.main()
