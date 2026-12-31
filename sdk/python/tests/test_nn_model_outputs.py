"""NNModel against a stand-in onnxruntime (sdk/python/eni/core.py).

onnxruntime is optional and not installed in CI, so these tests put a small
fake in sys.modules. Like test_band_power.py, the module is loaded straight
from its file, because `sdk/python/eni` collides by name with the root `eni`
package.
"""
import importlib.util
import os
import sys
import types
import unittest
from unittest.mock import patch

import numpy as np

_SDK_CORE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "eni", "core.py",
)


def _load_core():
    spec = importlib.util.spec_from_file_location("eni_sdk_core_nn_outputs", _SDK_CORE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


core = _load_core()


def _output(name, type_, shape):
    return types.SimpleNamespace(name=name, type=type_, shape=shape)


LABEL = _output("label", "tensor(int64)", [1])
SCORES = _output("scores", "tensor(float)", [1, 3])


class _Session:
    """Labels plus scores: class 2 always wins."""

    outputs = [LABEL, SCORES]

    def get_inputs(self):
        return [types.SimpleNamespace(name="x")]

    def get_outputs(self):
        return self.outputs

    def run(self, output_names, feeds):
        values = {"label": np.array([2], dtype=np.int64),
                  "scores": np.array([[0.0, 0.0, 4.0]], dtype=np.float32)}
        return [values[name] for name in output_names]


def _load(outputs):
    session = _Session()
    session.outputs = outputs
    ort = types.ModuleType("onnxruntime")
    ort.InferenceSession = lambda path, providers=None: session
    with patch.dict(sys.modules, {"onnxruntime": ort}):
        # The fake session ignores the path; load() only needs it to exist.
        return core.NNModel(__file__).load()


class TestScoreOutput(unittest.TestCase):
    def test_label_output_before_the_scores_is_skipped(self):
        model = _load([LABEL, SCORES])
        self.assertEqual(model.num_classes, 3)
        result = model.predict([0.0, 0.0])
        self.assertEqual(result["class_id"], 2)
        self.assertEqual(len(result["probabilities"]), 3)

    def test_scores_only_model_is_unchanged(self):
        model = _load([SCORES])
        self.assertEqual(model.num_classes, 3)
        self.assertEqual(model.predict([0.0, 0.0])["class_id"], 2)

    def test_model_without_scores_is_refused(self):
        with self.assertRaises(core.ENIError):
            _load([LABEL])


if __name__ == "__main__":
    unittest.main()
