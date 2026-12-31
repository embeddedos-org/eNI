"""Tests for NNModel and Decoder (sdk/python/eni/core.py).

onnxruntime is not installed in CI, so NNModel is driven through a small fake
`onnxruntime` module placed in `sys.modules` with `patch.dict` for the one
call that imports it. The fake has a single float output, so these tests do
not depend on which output NNModel reads scores from.

Left out on purpose, because open pull requests change that behaviour:
- probability-shaped model outputs (non-negative, summing to 1) going through
  softmax again: open PR #524. The logits used here have negative entries.
- choosing the score output among several outputs: open PR #500.
- Decoder hiding a loaded model's predict() error: open PR #492.
- Decoder on a window with a NaN sample: open PR #494.
- a Decoder sample_rate argument: open PR #496.

Like test_band_power.py, load the module straight from its file, because
`sdk/python/eni` collides by name with the root `eni` package.
"""
import importlib.util
import os
import sys
import tempfile
import types
import unittest
from unittest.mock import patch

import numpy as np

_SDK_CORE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "core.py",
)


def _load_sdk_core():
    spec = importlib.util.spec_from_file_location("eni_sdk_core_nn_decoder", _SDK_CORE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


sdk_core = _load_sdk_core()
NNModel = sdk_core.NNModel
Decoder = sdk_core.Decoder
DSPPipeline = sdk_core.DSPPipeline
ENIError = sdk_core.ENIError


class _Port:
    def __init__(self, name, shape, type_="tensor(float)"):
        self.name = name
        self.shape = shape
        self.type = type_


class _FakeSession:
    """Stands in for onnxruntime.InferenceSession."""

    def __init__(self, logits, inputs=None, outputs=None):
        self._logits = np.asarray(logits, dtype=np.float32)
        self._inputs = [_Port("x", [1, 5])] if inputs is None else inputs
        self._outputs = (
            [_Port("scores", [1, len(self._logits)])] if outputs is None else outputs
        )
        self.calls = []

    def get_inputs(self):
        return self._inputs

    def get_outputs(self):
        return self._outputs

    def run(self, output_names, feed):
        self.calls.append((output_names, feed))
        return [self._logits.reshape(1, -1)]


def _fake_ort(session):
    ort = types.ModuleType("onnxruntime")
    ort.created = []

    def InferenceSession(path, providers=None):
        ort.created.append((path, providers))
        return session

    ort.InferenceSession = InferenceSession
    return ort


def _softmax(x):
    e = np.exp(np.asarray(x, dtype=np.float64) - np.max(x))
    return e / e.sum()


class _ModelFileCase(unittest.TestCase):
    def setUp(self):
        fd, self.model_file = tempfile.mkstemp(suffix=".onnx")
        os.close(fd)
        self.addCleanup(os.remove, self.model_file)


class TestNNModelLoad(_ModelFileCase):
    def test_defaults(self):
        m = NNModel()
        self.assertIsNone(m.model_path)
        self.assertFalse(m._loaded)
        self.assertEqual(m.num_classes, 0)
        self.assertEqual(NNModel("a.onnx").model_path, "a.onnx")

    def test_load_without_any_path_raises(self):
        with self.assertRaisesRegex(ENIError, "Model file not found: None"):
            NNModel().load()

    def test_load_missing_file_raises(self):
        missing = self.model_file + ".does-not-exist"
        with self.assertRaisesRegex(ENIError, "Model file not found"):
            NNModel().load(missing)
        with self.assertRaisesRegex(ENIError, "Model file not found"):
            NNModel(missing).load()

    def test_missing_onnxruntime_is_reported_as_enierror(self):
        m = NNModel(self.model_file)
        # None in sys.modules makes `import onnxruntime` raise ImportError.
        with patch.dict(sys.modules, {"onnxruntime": None}):
            with self.assertRaisesRegex(ENIError, "onnxruntime is required"):
                m.load()
        self.assertFalse(m._loaded)

    def test_path_argument_overrides_model_path(self):
        session = _FakeSession([0.0, 1.0, -1.0])
        ort = _fake_ort(session)
        m = NNModel(self.model_file + ".does-not-exist")
        with patch.dict(sys.modules, {"onnxruntime": ort}):
            self.assertIs(m.load(self.model_file), m)
        self.assertEqual(ort.created, [(self.model_file, ["CPUExecutionProvider"])])

    def test_load_reads_names_and_num_classes(self):
        session = _FakeSession([0.0] * 4, inputs=[_Port("feat", [1, 5])],
                               outputs=[_Port("logits", [1, 4])])
        m = NNModel(self.model_file)
        with patch.dict(sys.modules, {"onnxruntime": _fake_ort(session)}):
            m.load()
        self.assertTrue(m._loaded)
        self.assertEqual(m._input_name, "feat")
        self.assertEqual(m._output_name, "logits")
        self.assertEqual(m.num_classes, 4)

    def test_num_classes_from_one_dimensional_output(self):
        session = _FakeSession([0.0] * 3, outputs=[_Port("logits", [3])])
        m = NNModel(self.model_file)
        with patch.dict(sys.modules, {"onnxruntime": _fake_ort(session)}):
            m.load()
        self.assertEqual(m.num_classes, 3)

    def test_model_without_inputs_or_outputs_is_refused(self):
        for inputs, outputs in [([], [_Port("y", [1, 2])]), ([_Port("x", [1, 5])], [])]:
            with self.subTest(inputs=len(inputs), outputs=len(outputs)):
                session = _FakeSession([0.0, 0.0], inputs=inputs, outputs=outputs)
                m = NNModel(self.model_file)
                with patch.dict(sys.modules, {"onnxruntime": _fake_ort(session)}):
                    with self.assertRaisesRegex(ENIError, "no inputs or outputs"):
                        m.load()
                self.assertFalse(m._loaded)


class TestNNModelPredict(_ModelFileCase):
    def _loaded_model(self, logits):
        session = _FakeSession(logits)
        m = NNModel(self.model_file)
        with patch.dict(sys.modules, {"onnxruntime": _fake_ort(session)}):
            m.load()
        return m, session

    def test_predict_requires_session(self):
        m = NNModel()
        m._loaded = True  # flag set but no session
        with self.assertRaisesRegex(ENIError, "Model not loaded"):
            m.predict([0.0] * 5)

    def test_softmax_of_logits(self):
        logits = [1.0, 3.0, -2.0, 0.5]
        m, _ = self._loaded_model(logits)
        out = m.predict([0.0] * 5)
        want = _softmax(logits)
        self.assertEqual(out["class_id"], 1)
        np.testing.assert_allclose(out["probabilities"], want, rtol=1e-6)
        self.assertAlmostEqual(out["confidence"], float(want[1]), places=6)
        self.assertAlmostEqual(sum(out["probabilities"]), 1.0, places=6)
        self.assertIsInstance(out["class_id"], int)
        self.assertIsInstance(out["confidence"], float)

    def test_large_logits_do_not_overflow(self):
        m, _ = self._loaded_model([1000.0, 1001.0, -5.0])
        out = m.predict([0.0] * 5)
        self.assertTrue(np.all(np.isfinite(out["probabilities"])))
        self.assertEqual(out["class_id"], 1)
        self.assertAlmostEqual(out["confidence"], float(_softmax([0.0, 1.0, -1006.0])[1]), places=5)

    def test_tie_picks_first_class(self):
        m, _ = self._loaded_model([2.0, 2.0, -1.0])
        self.assertEqual(m.predict([0.0] * 5)["class_id"], 0)

    def test_one_dimensional_input_gets_a_batch_axis(self):
        m, session = self._loaded_model([0.0, 1.0, -1.0])
        m.predict([1, 2, 3, 4, 5])
        output_names, feed = session.calls[-1]
        self.assertEqual(output_names, ["scores"])
        self.assertEqual(list(feed), ["x"])
        self.assertEqual(feed["x"].shape, (1, 5))
        self.assertEqual(feed["x"].dtype, np.float32)
        np.testing.assert_array_equal(feed["x"], [[1, 2, 3, 4, 5]])

    def test_two_dimensional_input_is_passed_unchanged(self):
        m, session = self._loaded_model([0.0, 1.0, -1.0])
        m.predict([[1.0, 2.0], [3.0, 4.0]])
        self.assertEqual(session.calls[-1][1]["x"].shape, (2, 2))


class TestDecoderEnergyFallback(unittest.TestCase):
    """Without a loaded model Decoder decides from relative alpha/beta power."""

    def _decoder_with_bands(self, delta, theta, alpha, beta, gamma):
        d = Decoder()
        bands = {"delta": delta, "theta": theta, "alpha": alpha,
                 "beta": beta, "gamma": gamma}
        d._dsp.compute_band_power = lambda psd: dict(bands)
        return d

    def test_defaults(self):
        d = Decoder()
        self.assertEqual(d.decoder_type, "energy")
        self.assertEqual(d._labels, Decoder.DEFAULT_LABELS)
        self.assertEqual(len(Decoder.DEFAULT_LABELS), 7)
        self.assertEqual(Decoder(labels=["a", "b"])._labels, ["a", "b"])
        self.assertFalse(d._model._loaded)

    def test_decode_initialises_its_dsp(self):
        d = Decoder()
        self.assertFalse(d._dsp._initialized)
        d.decode([0.0] * 256)
        self.assertTrue(d._dsp._initialized)

    def test_silence_is_idle_with_full_confidence(self):
        # total power 0 -> divided by 1.0 instead, ratios 0.
        self.assertEqual(Decoder().decode([0.0] * 512), {"intent": "idle", "confidence": 1.0})

    def test_alpha_sine_decodes_relax(self):
        fs = 256
        x = np.sin(2.0 * np.pi * 10.0 * np.arange(1024) / fs)
        d = Decoder()
        out = d.decode(x.tolist())
        bp = DSPPipeline().compute_band_power(DSPPipeline().compute_psd(x))
        self.assertEqual(out["intent"], "relax")
        self.assertAlmostEqual(out["confidence"], bp["alpha"] / sum(bp.values()), places=12)

    def test_beta_sine_decodes_focus(self):
        fs = 256
        x = np.sin(2.0 * np.pi * 20.0 * np.arange(1024) / fs)
        out = Decoder().decode(x.tolist())
        bp = DSPPipeline().compute_band_power(DSPPipeline().compute_psd(x))
        self.assertEqual(out["intent"], "focus")
        self.assertAlmostEqual(out["confidence"], bp["beta"] / sum(bp.values()), places=12)

    def test_delta_sine_decodes_idle(self):
        fs = 256
        x = np.sin(2.0 * np.pi * 2.0 * np.arange(1024) / fs)
        out = Decoder().decode(x.tolist())
        bp = DSPPipeline().compute_band_power(DSPPipeline().compute_psd(x))
        total = sum(bp.values())
        self.assertEqual(out["intent"], "idle")
        self.assertAlmostEqual(
            out["confidence"], 1.0 - bp["alpha"] / total - bp["beta"] / total, places=12)

    def test_alpha_ratio_exactly_04_is_not_relax(self):
        # alpha 2/5 == 0.4, beta 1/5 == 0.2: neither threshold is exceeded.
        out = self._decoder_with_bands(1.0, 1.0, 2.0, 1.0, 0.0).decode([0.0] * 256)
        self.assertEqual(out["intent"], "idle")
        self.assertAlmostEqual(out["confidence"], 0.4, places=12)

    def test_alpha_ratio_just_above_04_is_relax(self):
        out = self._decoder_with_bands(1.0, 1.0, 2.01, 1.0, 0.0).decode([0.0] * 256)
        self.assertEqual(out["intent"], "relax")
        self.assertAlmostEqual(out["confidence"], 2.01 / 5.01, places=12)

    def test_beta_ratio_exactly_03_is_not_focus(self):
        # alpha 3/10, beta 3/10.
        out = self._decoder_with_bands(3.0, 1.0, 3.0, 3.0, 0.0).decode([0.0] * 256)
        self.assertEqual(out["intent"], "idle")
        self.assertAlmostEqual(out["confidence"], 0.4, places=12)

    def test_beta_ratio_just_above_03_is_focus(self):
        out = self._decoder_with_bands(3.0, 1.0, 3.0, 3.1, 0.0).decode([0.0] * 256)
        self.assertEqual(out["intent"], "focus")
        self.assertAlmostEqual(out["confidence"], 3.1 / 10.1, places=12)

    def test_relax_checked_before_focus(self):
        # alpha 0.5 and beta 0.5 both exceed their thresholds: relax wins.
        out = self._decoder_with_bands(0.0, 0.0, 1.0, 1.0, 0.0).decode([0.0] * 256)
        self.assertEqual(out, {"intent": "relax", "confidence": 0.5})


class TestDecoderWithModel(_ModelFileCase):
    """A loaded NNModel replaces the energy rule (integration through load())."""

    def _decoder(self, logits, labels=None):
        session = _FakeSession(logits)
        d = Decoder(labels=labels)
        with patch.dict(sys.modules, {"onnxruntime": _fake_ort(session)}):
            d._model.load(self.model_file)
        return d, session

    def test_model_class_mapped_to_label(self):
        d, _ = self._decoder([-1.0, -1.0, 4.0, 0.0])  # class 2
        out = d.decode([0.0] * 256)
        self.assertEqual(out["intent"], "right_hand")
        self.assertAlmostEqual(out["confidence"], float(_softmax([-1.0, -1.0, 4.0, 0.0])[2]), places=6)

    def test_custom_labels(self):
        d, _ = self._decoder([0.0, 3.0, -1.0], labels=["rest", "move", "blink"])
        self.assertEqual(d.decode([0.0] * 256)["intent"], "move")

    def test_class_beyond_labels_gets_generic_name(self):
        # Class 2 with 2 labels: index == len(labels) is out of range.
        d, _ = self._decoder([0.0, 0.0, 5.0], labels=["rest", "move"])
        self.assertEqual(d.decode([0.0] * 256)["intent"], "class_2")
        # Class 1 with 2 labels is the last valid label.
        d, _ = self._decoder([0.0, 5.0, -1.0], labels=["rest", "move"])
        self.assertEqual(d.decode([0.0] * 256)["intent"], "move")

    def test_model_receives_band_powers_in_order(self):
        fs = 256
        x = np.sin(2.0 * np.pi * 10.0 * np.arange(512) / fs) + 0.5 * np.sin(
            2.0 * np.pi * 20.0 * np.arange(512) / fs)
        d, session = self._decoder([0.0, 1.0, -1.0])
        d.decode(x.tolist())
        bp = DSPPipeline().compute_band_power(DSPPipeline().compute_psd(x))
        fed = session.calls[-1][1]["x"]
        np.testing.assert_allclose(
            fed[0], [bp["delta"], bp["theta"], bp["alpha"], bp["beta"], bp["gamma"]],
            rtol=1e-6)


if __name__ == "__main__":
    unittest.main()
