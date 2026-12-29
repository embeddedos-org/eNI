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
    spec = importlib.util.spec_from_file_location("eni_sdk_core_nn", _SDK_CORE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


core = _load_core()


class _Session:
    def __init__(self, scores):
        self._scores = np.asarray([scores], dtype=np.float32)

    def get_inputs(self):
        return [types.SimpleNamespace(name="x")]

    def get_outputs(self):
        return [types.SimpleNamespace(name="y", shape=[1, self._scores.shape[1]],
                                      type="tensor(float)")]

    def run(self, output_names, feeds):
        return [self._scores]


def _predict(scores):
    ort = types.ModuleType("onnxruntime")
    ort.InferenceSession = lambda path, providers=None: _Session(scores)
    with patch.dict(sys.modules, {"onnxruntime": ort}):
        # The fake session ignores the path; load() only needs it to exist.
        return core.NNModel(__file__).load().predict([0.0, 0.0])


class TestPredictProbabilities(unittest.TestCase):
    def test_probability_output_is_not_softmaxed_again(self):
        result = _predict([0.02, 0.96, 0.02])
        self.assertEqual(result["class_id"], 1)
        self.assertAlmostEqual(result["confidence"], 0.96, places=5)
        np.testing.assert_allclose(result["probabilities"], [0.02, 0.96, 0.02],
                                   atol=1e-6)

    def test_logits_still_go_through_softmax(self):
        for logits in ([4.0, 0.0, 0.0], [-1.0, 1.0, 1.0]):
            with self.subTest(logits=logits):
                want = np.exp(logits) / np.sum(np.exp(logits))
                np.testing.assert_allclose(_predict(logits)["probabilities"], want,
                                           rtol=1e-5)


if __name__ == "__main__":
    unittest.main()
