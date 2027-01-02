"""Tests for FeedbackController, ENIError and ENIProvider's connection state
(sdk/python/eni/core.py).

test_provider_no_native.py already checks that poll() never touches a native
library, returns 64 float samples and refuses to run before connect(). This
file covers the rest of the pure-Python behaviour: connect/disconnect state,
the context manager (including on an exception), __del__, and the rule
matching in FeedbackController.

Left out on purpose, because open pull requests change that behaviour:
- whether FeedbackController.process() returns feedback after stop(), and
  whether a new controller starts active: open PR #498. Only the start()/
  stop() toggle itself is checked here.
- the packet timestamp's relation to the wall clock: open PR #502. Only its
  type is checked.

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package.
"""
import importlib.util
import math
import os
import unittest
from unittest import mock

_SDK_CORE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "core.py",
)


def _load_sdk_core():
    spec = importlib.util.spec_from_file_location("eni_sdk_core_feedback_provider", _SDK_CORE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


sdk_core = _load_sdk_core()
ENIError = sdk_core.ENIError
ENIProvider = sdk_core.ENIProvider
FeedbackController = sdk_core.FeedbackController
Decoder = sdk_core.Decoder


class TestENIError(unittest.TestCase):
    def test_is_an_exception_with_its_message(self):
        self.assertTrue(issubclass(ENIError, Exception))
        err = ENIError("boom")
        self.assertEqual(str(err), "boom")
        with self.assertRaises(Exception):
            raise err


class TestProviderConnection(unittest.TestCase):
    def test_defaults(self):
        p = ENIProvider()
        self.assertEqual(p._provider_type, "simulator")
        self.assertFalse(p._connected)
        self.assertEqual(p._num_channels, 64)
        self.assertEqual(p._sample_rate, 256)
        self.assertEqual(ENIProvider("eeg")._provider_type, "eeg")

    def test_connect_returns_self(self):
        p = ENIProvider()
        self.assertIs(p.connect(), p)
        self.assertTrue(p._connected)
        p.disconnect()

    def test_poll_after_disconnect_raises(self):
        p = ENIProvider().connect()
        p.poll()
        p.disconnect()
        self.assertFalse(p._connected)
        with self.assertRaisesRegex(ENIError, "not connected"):
            p.poll()

    def test_reconnect_after_disconnect(self):
        p = ENIProvider().connect()
        p.disconnect()
        p.connect()
        self.assertEqual(len(p.poll()["samples"]), 64)
        p.disconnect()

    def test_disconnect_when_not_connected_is_harmless(self):
        p = ENIProvider()
        p.disconnect()
        p.disconnect()
        self.assertFalse(p._connected)

    def test_packet_follows_channel_count(self):
        p = ENIProvider().connect()
        p._num_channels = 8
        pkt = p.poll()
        p.disconnect()
        self.assertEqual(pkt["num_channels"], 8)
        self.assertEqual(len(pkt["samples"]), 8)
        self.assertTrue(all(math.isfinite(s) for s in pkt["samples"]))
        self.assertIsInstance(pkt["timestamp"], int)


class TestProviderContextManager(unittest.TestCase):
    def test_with_yields_connected_provider_and_disconnects(self):
        p = ENIProvider()
        with p as inside:
            self.assertIs(inside, p)
            self.assertTrue(p._connected)
        self.assertFalse(p._connected)

    def test_exception_inside_with_disconnects_and_propagates(self):
        p = ENIProvider()
        with self.assertRaisesRegex(ValueError, "inside"):
            with p:
                raise ValueError("inside")
        self.assertFalse(p._connected)

    def test_poll_error_inside_with_propagates(self):
        p = ENIProvider()
        with self.assertRaises(ENIError):
            with p:
                p.disconnect()
                p.poll()
        self.assertFalse(p._connected)


class TestProviderDel(unittest.TestCase):
    def test_del_disconnects_a_connected_provider(self):
        p = ENIProvider().connect()
        with mock.patch.object(p, "disconnect", wraps=p.disconnect) as disc:
            p.__del__()
        disc.assert_called_once_with()
        self.assertFalse(p._connected)

    def test_del_skips_disconnect_when_not_connected(self):
        p = ENIProvider()
        with mock.patch.object(p, "disconnect") as disc:
            p.__del__()
        disc.assert_not_called()


class TestFeedbackController(unittest.TestCase):
    def test_no_rules_gives_none(self):
        self.assertIsNone(FeedbackController().process({"intent": "relax"}))

    def test_result_has_exactly_stim_type_and_amplitude(self):
        fc = FeedbackController()
        fc.add_rule("relax", "audio", 0.25)
        self.assertEqual(fc.process({"intent": "relax", "confidence": 0.9}),
                         {"stim_type": "audio", "amplitude": 0.25})

    def test_rule_is_stored_as_given(self):
        fc = FeedbackController()
        fc.add_rule("focus", "visual", 0)
        self.assertEqual(fc._rules, [{"intent": "focus", "stim_type": "visual", "amplitude": 0}])

    def test_first_matching_rule_wins(self):
        fc = FeedbackController()
        fc.add_rule("focus", "haptic", 0.1)
        fc.add_rule("focus", "audio", 0.9)
        self.assertEqual(fc.process({"intent": "focus"}),
                         {"stim_type": "haptic", "amplitude": 0.1})

    def test_later_rule_matches_when_earlier_do_not(self):
        fc = FeedbackController()
        fc.add_rule("idle", "none", 0.0)
        fc.add_rule("relax", "audio", 0.3)
        fc.add_rule("focus", "visual", 0.7)
        self.assertEqual(fc.process({"intent": "focus"})["stim_type"], "visual")
        self.assertEqual(fc.process({"intent": "relax"})["stim_type"], "audio")

    def test_intent_match_is_exact(self):
        fc = FeedbackController()
        fc.add_rule("focus", "visual", 0.7)
        for intent in ("Focus", "focus ", "foc", ""):
            with self.subTest(intent=intent):
                self.assertIsNone(fc.process({"intent": intent}))

    def test_missing_intent_key_matches_no_string_rule(self):
        fc = FeedbackController()
        fc.add_rule("focus", "visual", 0.7)
        self.assertIsNone(fc.process({}))
        self.assertIsNone(fc.process({"confidence": 1.0}))

    def test_start_and_stop_toggle_active(self):
        fc = FeedbackController()
        fc.start()
        self.assertTrue(fc._active)
        fc.stop()
        self.assertFalse(fc._active)
        fc.start()
        self.assertTrue(fc._active)

    def test_decoder_output_drives_a_rule(self):
        """Integration: Decoder.decode() output fed straight into process()."""
        fc = FeedbackController()
        fc.add_rule("idle", "haptic", 0.5)
        decoded = Decoder().decode([0.0] * 512)  # silence decodes as idle
        self.assertEqual(decoded["intent"], "idle")
        self.assertEqual(fc.process(decoded), {"stim_type": "haptic", "amplitude": 0.5})


if __name__ == "__main__":
    unittest.main()
