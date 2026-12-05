"""Tests for NeuralStream.to_dataframe column-count handling."""

import pytest
import numpy as np
import pandas as pd

from eni.stream import NeuralStream


class DummyProvider:
    def poll(self):
        return {}


def _make_packets(num_packets, samples_per_packet):
    """Create packets with a given number of samples per packet."""
    return [
        {"samples": list(range(samples_per_packet)), "timestamp": float(i)}
        for i in range(num_packets)
    ]


class TestToDataframeColumnCount:
    """Verify to_dataframe works when packets have fewer channels than num_channels."""

    def test_fewer_samples_than_num_channels(self):
        """When packets contain 8 samples but num_channels defaults to 64,
        the DataFrame should have 8 channel columns, not raise ValueError."""
        stream = NeuralStream(DummyProvider())
        packets = _make_packets(3, samples_per_packet=8)
        df = stream.to_dataframe(packets, num_channels=64)
        # 8 channel columns + 1 timestamp column
        assert list(df.columns[:8]) == [f"ch_{i}" for i in range(8)]
        assert "timestamp" in df.columns
        assert len(df) == 3

    def test_exact_channel_count(self):
        """When packets have exactly num_channels samples, it should work."""
        stream = NeuralStream(DummyProvider())
        packets = _make_packets(2, samples_per_packet=4)
        df = stream.to_dataframe(packets, num_channels=4)
        assert list(df.columns[:4]) == [f"ch_{i}" for i in range(4)]
        assert len(df) == 2

    def test_custom_channel_names_fewer_samples(self):
        """Custom channel_names should be sliced to actual data width."""
        stream = NeuralStream(DummyProvider())
        packets = _make_packets(2, samples_per_packet=3)
        names = [f"eeg_{i}" for i in range(64)]
        df = stream.to_dataframe(packets, num_channels=64, channel_names=names)
        assert list(df.columns[:3]) == ["eeg_0", "eeg_1", "eeg_2"]
        assert "timestamp" in df.columns
