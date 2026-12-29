# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""The headers of the DSP, maths, NN and TinyML modules must be usable from C++.

Without extern "C", a C++ caller compiles but fails to link, because it looks
for mangled names that the C objects do not have.
"""

from pathlib import Path

import pytest

COMMON = Path(__file__).resolve().parents[2] / "common"
MODULES = ("dsp", "math", "nn", "tinyml")
HEADERS = sorted(h for m in MODULES for h in (COMMON / m / "include" / "eni").glob("*.h"))


def test_headers_found():
    assert len(HEADERS) >= len(MODULES)


@pytest.mark.parametrize("header", HEADERS, ids=lambda h: h.name)
def test_header_declares_c_linkage(header):
    assert 'extern "C" {' in header.read_text(encoding="utf-8")
