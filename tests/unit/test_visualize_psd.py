"""Regression tests for the PSD frequency axis in eni.visualize.plot_psd.

The visualize module lives under sdk/python/eni/ (the SDK package), not the
root eni/ package.  The test runs in a subprocess with the correct sys.path
to avoid shadowing from the root package.
"""
import json
import os
import subprocess
import sys

import pytest

pytest.importorskip("matplotlib", reason="matplotlib required for PSD visualisation tests")

_SDK = os.path.join(os.path.dirname(__file__), '..', '..', 'sdk', 'python')


def _run(script: str) -> dict:
    """Run a Python snippet with the SDK on sys.path and return JSON output."""
    preamble = f"import sys; sys.path.insert(0, {_SDK!r})\n"
    result = subprocess.run(
        [sys.executable, "-I", "-c", preamble + script],
        capture_output=True, text=True,
        env={**os.environ, "MPLBACKEND": "Agg"},
    )
    if result.returncode != 0:
        raise RuntimeError(result.stderr)
    return json.loads(result.stdout)


def test_psd_frequency_axis_matches_fft_bins():
    """The x-axis of the PSD plot must use FFT bin frequencies
    (i * sample_rate / fft_size), not np.linspace which places the
    last bin at the Nyquist frequency instead of one bin below it."""
    data = _run("""
import json, numpy as np
from eni.visualize import plot_psd

sample_rate, fft_size = 256, 256
n_bins = fft_size // 2
psd = np.ones(n_bins)
fig = plot_psd(psd, sample_rate=sample_rate, fft_size=fft_size)
ax = fig.axes[0]
freqs = ax.lines[0].get_xdata().tolist()
json.dump({"freqs": freqs, "n_bins": n_bins}, __import__('sys').stdout)
""")
    import numpy as np
    freqs = np.array(data["freqs"])
    n_bins = data["n_bins"]
    expected = np.arange(n_bins) * (256 / 256)
    np.testing.assert_allclose(freqs, expected)
    assert freqs[-1] < 128.0, f"Last bin {freqs[-1]} should be below Nyquist 128"


def test_psd_band_highlight_uses_half_open_interval():
    """The delta band highlight [0.5, 4) must not include the bin at exactly
    4 Hz, matching the half-open convention in compute_band_power."""
    data = _run("""
import json, numpy as np
from eni.visualize import plot_psd

psd = np.ones(128)
fig = plot_psd(psd, sample_rate=256, fft_size=256)
ax = fig.axes[0]
# delta band is first fill collection
delta_fill = ax.collections[0]
paths = delta_fill.get_paths()
xs = paths[0].vertices[:, 0].tolist() if paths else []
json.dump({"delta_xs": xs}, __import__('sys').stdout)
""")
    delta_xs = data["delta_xs"]
    assert 4.0 not in delta_xs, "4 Hz should not be in the delta band [0.5, 4)"
