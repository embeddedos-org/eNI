"""eNI Stream — Real-time data streaming utilities."""

import asyncio
import time


class NeuralStream:
    """Async generator for real-time neural data streaming."""

    def __init__(self, provider, sample_rate=256):
        self._provider = provider
        self._sample_rate = sample_rate
        self._running = False

    async def start(self):
        """Start streaming neural data at ``sample_rate`` packets per second.

        Packets are due at fixed times, so the time that polling, the
        consumer and the sleep's own overhead take does not slow the stream
        down. A late packet is sent at once until the stream has caught up.
        """
        self._running = True
        interval = 1.0 / self._sample_rate
        due = time.perf_counter()
        while self._running:
            packet = self._provider.poll()
            yield packet
            due += interval
            await asyncio.sleep(max(0.0, due - time.perf_counter()))

    def stop(self):
        """Stop the stream."""
        self._running = False

    def to_numpy(self, packets, num_channels=64):
        """Convert a list of packets to a NumPy array."""
        try:
            import numpy as np
            data = [p["samples"][:num_channels] for p in packets]
            return np.array(data, dtype=np.float32)
        except ImportError:
            raise ImportError("NumPy is required: pip install numpy")

    def to_dataframe(self, packets, num_channels=64, channel_names=None):
        """Convert packets to a Pandas DataFrame.

        Column names follow the actual width of the array ``to_numpy()``
        returns rather than ``num_channels``: packets can carry fewer samples
        than requested, and naming more columns than the array has is the
        mismatch reported in #111.

        Two empty-input results are deliberate rather than errors. An empty
        ``packets`` list yields an empty frame with only a ``timestamp``
        column, and packets whose ``samples`` are all empty yield a
        timestamp-only frame with no channel columns. Both say "no channel
        data" in the shape of the result instead of raising.
        """
        try:
            import pandas as pd
            import numpy as np
            data = self.to_numpy(packets, num_channels)
            if data.ndim < 2:
                # With no packets at all to_numpy() returns a 1-D empty array,
                # which has no second dimension to read a channel count from.
                data = data.reshape(len(packets), 0)
            actual_channels = data.shape[1]
            if channel_names is None:
                channel_names = [f"ch_{i}" for i in range(actual_channels)]
            df = pd.DataFrame(data, columns=channel_names[:actual_channels])
            df["timestamp"] = [p.get("timestamp", i) for i, p in enumerate(packets)]
            return df
        except ImportError:
            raise ImportError("Pandas and NumPy required: pip install pandas numpy")


class BufferedStream:
    """Synchronous buffered stream for batch processing."""

    def __init__(self, provider, buffer_size=256):
        self._provider = provider
        self._buffer_size = buffer_size
        self._buffer = []

    def collect(self, num_samples=None):
        """Collect samples into a buffer.

        ``num_samples=None`` collects ``buffer_size`` samples. Any other
        value is the count, so 0 collects nothing (``epoch()`` asks for 0
        when the duration is shorter than one sample period).
        """
        n = self._buffer_size if num_samples is None else num_samples
        samples = []
        for _ in range(n):
            packet = self._provider.poll()
            samples.append(packet)
        return samples

    def epoch(self, duration_ms, sample_rate=256):
        """Collect an epoch of fixed duration."""
        num_samples = int(duration_ms * sample_rate / 1000)
        return self.collect(num_samples)
