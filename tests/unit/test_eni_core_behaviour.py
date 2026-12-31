"""Behaviour of eni/core.py that test_eni_core.py does not pin.

test_eni_core.py checks that each class works at all (defaults, one value,
init/load required, first rule wins). These tests pin the numbers: the
decoder's bins and rounding, the model's confidence, the FFT clamp at its
boundary, the context manager on an exception, what each call leaves
unchanged, and the classes used together the way the root package is used.

NNModel.load() is given an existing file (this one): open PR #426 makes it
refuse a missing path, and these tests do not depend on that either way.
"""
import unittest

from eni.core import (
    Decoder,
    DSPPipeline,
    ENIError,
    ENIProvider,
    FeedbackController,
    NNModel,
)


def _loaded_model():
    m = NNModel()
    m.load(__file__)
    return m


class TestENIErrorBehaviour(unittest.TestCase):
    def test_is_an_exception_subclass(self):
        self.assertTrue(issubclass(ENIError, Exception))
        self.assertFalse(issubclass(ENIError, (ValueError, RuntimeError)))

    def test_messages_name_the_missing_step(self):
        with self.assertRaisesRegex(ENIError, "initialized"):
            DSPPipeline().process([1.0])
        with self.assertRaisesRegex(ENIError, "loaded"):
            NNModel().predict([1.0])


class TestENIProviderBehaviour(unittest.TestCase):
    def test_exception_in_block_disconnects_and_propagates(self):
        p = ENIProvider()
        with self.assertRaises(KeyError):
            with p:
                self.assertTrue(p._connected)
                raise KeyError("boom")
        self.assertFalse(p._connected)

    def test_connect_and_disconnect_are_idempotent(self):
        p = ENIProvider()
        p.disconnect()
        self.assertFalse(p._connected)
        p.connect()
        p.connect()
        self.assertTrue(p._connected)
        p.disconnect()
        p.disconnect()
        self.assertFalse(p._connected)

    def test_instances_are_independent(self):
        a, b = ENIProvider("simulator"), ENIProvider("hardware")
        a.connect()
        self.assertTrue(a._connected)
        self.assertFalse(b._connected)
        self.assertEqual(b._provider_type, "hardware")

    def test_provider_can_be_reused_after_the_block(self):
        p = ENIProvider()
        with p:
            pass
        with p:
            self.assertTrue(p._connected)
        self.assertFalse(p._connected)


class TestDSPPipelineBehaviour(unittest.TestCase):
    def test_fft_size_clamp_boundary(self):
        self.assertEqual(DSPPipeline.MAX_FFT_SIZE, 512)
        self.assertEqual(DSPPipeline(fft_size=511).fft_size, 511)
        self.assertEqual(DSPPipeline(fft_size=512).fft_size, 512)
        self.assertEqual(DSPPipeline(fft_size=513).fft_size, 512)

    def test_custom_sample_rate_and_channels_kept(self):
        d = DSPPipeline(sample_rate=1000, fft_size=64, channels=8)
        self.assertEqual((d.sample_rate, d.fft_size, d.channels), (1000, 64, 8))

    def test_init_does_not_change_configuration(self):
        d = DSPPipeline(sample_rate=500, fft_size=128, channels=4)
        d.init()
        d.init()
        self.assertTrue(d._initialized)
        self.assertEqual((d.sample_rate, d.fft_size, d.channels), (500, 128, 4))

    def test_process_squares_magnitudes(self):
        d = DSPPipeline()
        d.init()
        self.assertEqual(d.process([0.0, -3.0, 3.0, 0.5]), [0.0, 9.0, 9.0, 0.25])
        self.assertEqual(d.process([-1e3]), [1e6])

    def test_process_single_sample_and_input_untouched(self):
        d = DSPPipeline()
        d.init()
        samples = [-2.0]
        out = d.process(samples)
        self.assertEqual(out, [4.0])
        self.assertEqual(samples, [-2.0])
        self.assertIsNot(out, samples)

    def test_uninitialised_pipeline_refuses_even_empty_input(self):
        with self.assertRaises(ENIError):
            DSPPipeline().process([])


class TestNNModelBehaviour(unittest.TestCase):
    def test_confidence_is_absolute_mean(self):
        m = _loaded_model()
        self.assertAlmostEqual(m.predict([0.2, 0.4])["confidence"], 0.3)
        self.assertAlmostEqual(m.predict([-0.2, -0.4])["confidence"], 0.3)
        self.assertAlmostEqual(m.predict([0.9, -0.5])["confidence"], 0.2)
        self.assertEqual(m.predict([0.0, 0.0])["confidence"], 0.0)

    def test_confidence_clamped_to_one_on_both_signs(self):
        m = _loaded_model()
        self.assertEqual(m.predict([1.0])["confidence"], 1.0)
        self.assertEqual(m.predict([5.0, 3.0])["confidence"], 1.0)
        self.assertEqual(m.predict([-5.0])["confidence"], 1.0)

    def test_result_keys(self):
        r = _loaded_model().predict([0.5])
        self.assertEqual(set(r), {"intent", "confidence"})

    def test_failed_predict_does_not_load(self):
        m = NNModel()
        for _ in range(2):
            with self.assertRaises(ENIError):
                m.predict([0.5])

    def test_load_is_per_instance_and_repeatable(self):
        a, b = NNModel(), NNModel()
        a.load(__file__)
        a.load(__file__)
        self.assertEqual(a.predict([0.5])["confidence"], 0.5)
        with self.assertRaises(ENIError):
            b.predict([0.5])

    def test_predict_does_not_modify_features(self):
        features = [0.1, -0.7]
        _loaded_model().predict(features)
        self.assertEqual(features, [0.1, -0.7])


class TestDecoderBehaviour(unittest.TestCase):
    def test_intent_order(self):
        self.assertEqual(Decoder.INTENTS,
                         ["idle", "left", "right", "up", "down", "select", "back"])

    def test_each_bin_maps_to_its_intent(self):
        d = Decoder()
        n = len(Decoder.INTENTS)
        for k, intent in enumerate(Decoder.INTENTS):
            with self.subTest(intent=intent):
                low = (k + 0.01) / n   # just inside the bin
                mid = (k + 0.5) / n
                high = (k + 0.99) / n  # just below the next bin
                for score in (low, mid, high):
                    self.assertEqual(d.decode([score])["intent"], intent, score)

    def test_bin_edges(self):
        d = Decoder()
        self.assertEqual(d.decode([0.0])["intent"], "idle")
        self.assertEqual(d.decode([0.142])["intent"], "idle")   # < 1/7
        self.assertEqual(d.decode([0.143])["intent"], "left")   # > 1/7
        self.assertEqual(d.decode([0.857])["intent"], "select")  # < 6/7
        self.assertEqual(d.decode([0.858])["intent"], "back")    # > 6/7

    def test_score_is_mean_absolute_value(self):
        d = Decoder()
        # mean(|-0.5|, |0.5|) = 0.5 -> bin 3; a plain mean (0.0) would be idle
        r = d.decode([-0.5, 0.5])
        self.assertEqual(r["intent"], "up")
        self.assertEqual(r["confidence"], 0.5)
        self.assertEqual(d.decode([-0.3])["confidence"], 0.3)

    def test_confidence_rounded_to_four_places(self):
        d = Decoder()
        self.assertEqual(d.decode([0.123456])["confidence"], 0.1235)
        self.assertEqual(d.decode([1.0, 0.0, 0.0])["confidence"], 0.3333)

    def test_confidence_capped_at_one(self):
        d = Decoder()
        self.assertEqual(d.decode([3.0])["confidence"], 1.0)
        self.assertEqual(d.decode([1.0])["confidence"], 1.0)

    def test_empty_features_confidence_zero(self):
        self.assertEqual(Decoder().decode([]), {"intent": "idle", "confidence": 0.0})

    def test_decode_does_not_modify_features(self):
        features = [-0.4, 0.2]
        Decoder().decode(features)
        self.assertEqual(features, [-0.4, 0.2])


class TestFeedbackControllerBehaviour(unittest.TestCase):
    def test_rule_for_each_intent(self):
        c = FeedbackController()
        c.add_rule("left", "haptic", 0.1)
        c.add_rule("right", "visual", 0.2)
        c.add_rule("select", "audio", 0.3)
        self.assertEqual(c.process({"intent": "right"}),
                         {"stim_type": "visual", "intensity": 0.2})
        self.assertEqual(c.process({"intent": "select"}),
                         {"stim_type": "audio", "intensity": 0.3})
        self.assertEqual(c.process({"intent": "left"}),
                         {"stim_type": "haptic", "intensity": 0.1})

    def test_match_is_exact_and_case_sensitive(self):
        c = FeedbackController()
        c.add_rule("left", "haptic", 0.5)
        for intent in ("Left", "left ", "lef", "leftx"):
            with self.subTest(intent=intent):
                self.assertIsNone(c.process({"intent": intent}))

    def test_intensity_passed_through_unchanged(self):
        c = FeedbackController()
        c.add_rule("up", "haptic", 0)
        c.add_rule("down", "haptic", 1.75)
        self.assertEqual(c.process({"intent": "up"})["intensity"], 0)
        self.assertEqual(c.process({"intent": "down"})["intensity"], 1.75)

    def test_returned_command_is_a_copy(self):
        c = FeedbackController()
        c.add_rule("left", "haptic", 0.5)
        first = c.process({"intent": "left"})
        first["intensity"] = 99.0
        self.assertEqual(c.process({"intent": "left"})["intensity"], 0.5)

    def test_other_keys_of_the_decoded_dict_are_ignored(self):
        c = FeedbackController()
        c.add_rule("left", "haptic", 0.5)
        r = c.process({"intent": "left", "confidence": 0.0, "extra": [1]})
        self.assertEqual(r, {"stim_type": "haptic", "intensity": 0.5})

    def test_controllers_do_not_share_rules(self):
        a, b = FeedbackController(), FeedbackController()
        a.add_rule("left", "haptic", 0.5)
        self.assertIsNone(b.process({"intent": "left"}))


class TestPipeline(unittest.TestCase):
    """The classes chained the way the package is meant to be used."""

    def test_dsp_decoder_feedback_chain(self):
        dsp = DSPPipeline(channels=2)
        dsp.init()
        dec = Decoder()
        fb = FeedbackController()
        fb.add_rule("up", "haptic", 0.4)
        fb.add_rule("back", "visual", 0.9)

        with ENIProvider() as provider:
            self.assertTrue(provider._connected)
            # power [0.25, 0.25] -> score 0.25 -> bin 1 (left): no rule
            self.assertIsNone(fb.process(dec.decode(dsp.process([0.5, -0.5]))))
            # power [0.49, 0.49] -> score 0.49 -> bin 3 (up)
            decoded = dec.decode(dsp.process([0.7, -0.7]))
            self.assertEqual(decoded["intent"], "up")
            self.assertEqual(fb.process(decoded), {"stim_type": "haptic", "intensity": 0.4})
            # power [4, 4] -> score 4 -> last bin (back), confidence capped
            decoded = dec.decode(dsp.process([2.0, -2.0]))
            self.assertEqual(decoded, {"intent": "back", "confidence": 1.0})
            self.assertEqual(fb.process(decoded), {"stim_type": "visual", "intensity": 0.9})
        self.assertFalse(provider._connected)

    def test_model_output_drives_feedback(self):
        fb = FeedbackController()
        fb.add_rule("idle", "none", 0.0)
        out = _loaded_model().predict([0.2, 0.2])
        self.assertEqual(fb.process(out), {"stim_type": "none", "intensity": 0.0})


if __name__ == "__main__":
    unittest.main()
