"""Regression: Decoder.decode wraps high-score intent back to idle.

When ``score`` is exactly 1.0, ``int(1.0 * 7) % 7 == 0`` maps to
``"idle"`` instead of the highest-index intent.  A confidence-1.0
result labelled "idle" is contradictory — high activation should never
decode as the resting state.
"""
import unittest

from eni.core import Decoder


class TestDecoderIntentWrap(unittest.TestCase):
    def test_score_one_does_not_wrap_to_idle(self):
        """features=[1.0] -> score=1.0 must NOT map to idle."""
        d = Decoder()
        result = d.decode([1.0])
        self.assertNotEqual(
            result["intent"], "idle",
            "score=1.0 wrapped index to 0 (idle); expected last intent",
        )

    def test_high_score_does_not_wrap(self):
        """features=[2.0, 2.0] -> score=2.0 must not wrap to idle."""
        d = Decoder()
        result = d.decode([2.0, 2.0])
        self.assertNotEqual(result["intent"], "idle")

    def test_just_below_boundary_still_works(self):
        """score just below 1.0 should produce intent index 6 (back)."""
        d = Decoder()
        # 0.99 -> int(0.99*7)=int(6.93)=6 -> "back"
        result = d.decode([0.99])
        self.assertEqual(result["intent"], "back")


if __name__ == "__main__":
    unittest.main()
