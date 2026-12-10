# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""Unit tests for the uncovered validation paths in tools/quantize_model.py.

Covers read_eni_model's version/layer-count/weight-count guards, the
already-quantized refusal, the --info ONNX path without the onnx package,
and the _output_valid fail-closed gates (zero-weight and bad-dequant
outputs are never written, and a pre-existing file at the output path is
left untouched). Part of the eNI#44 coverage drive.
"""

import os
import struct
import tempfile
import unittest
from contextlib import ExitStack
from unittest.mock import patch

from tools.quantize_model import (
    MODEL_MAGIC,
    VERSION_FLOAT,
    VERSION_QUANTIZED,
    main,
    read_eni_model,
    write_eni_model,
)

try:
    import onnx  # noqa: F401

    HAS_ONNX = True
except ImportError:
    HAS_ONNX = False


def _header(version, n_layers):
    return struct.pack("<III", MODEL_MAGIC, version, n_layers)


def _layer_header(name, input_size, output_size, activation=1):
    name_b = name.encode("utf-8")[:32].ljust(32, b"\x00")
    return name_b + struct.pack("<III", input_size, output_size, activation)


class TestReadValidation(unittest.TestCase):
    def _write(self, d, blob):
        p = os.path.join(d, "m.eni_model")
        with open(p, "wb") as f:
            f.write(blob)
        return p

    def test_rejects_unsupported_version(self):
        with tempfile.TemporaryDirectory() as d:
            p = self._write(d, _header(99, 1))
            with self.assertRaisesRegex(ValueError, "unsupported eNI model version"):
                read_eni_model(p)

    def test_rejects_zero_layer_count(self):
        with tempfile.TemporaryDirectory() as d:
            p = self._write(d, _header(VERSION_FLOAT, 0))
            with self.assertRaisesRegex(ValueError, "implausible layer count"):
                read_eni_model(p)

    def test_rejects_implausible_weight_count(self):
        with tempfile.TemporaryDirectory() as d:
            blob = _header(VERSION_FLOAT, 1) + _layer_header("l", 0, 5)
            p = self._write(d, blob)
            with self.assertRaisesRegex(ValueError, "implausible weight count"):
                read_eni_model(p)

    def test_reads_quantized_v2(self):
        # The v2 path the re-quantize refusal depends on.
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "q.eni_model")
            write_eni_model(
                inp,
                [
                    {
                        "name": "dense_0",
                        "input_size": 4,
                        "output_size": 2,
                        "activation": 1,
                        "weights": [1, -2, 3, -4, 5, -6, 7, -8],
                        "scale": 0.1,
                        "zero_point": 0,
                    }
                ],
                quantized=True,
            )
            model = read_eni_model(inp)
            self.assertEqual(model["version"], VERSION_QUANTIZED)
            self.assertEqual(len(model["layers"]), 1)


class TestMainValidation(unittest.TestCase):
    def _write_float_model(self, path, weights):
        write_eni_model(
            path,
            [
                {
                    "name": "dense_0",
                    "input_size": 4,
                    "output_size": 2,
                    "activation": 1,
                    "weights": weights,
                }
            ],
            quantized=False,
        )

    def test_refuses_already_quantized(self):
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "q.eni_model")
            out = os.path.join(d, "o.q")
            write_eni_model(
                inp,
                [
                    {
                        "name": "dense_0",
                        "input_size": 4,
                        "output_size": 2,
                        "activation": 1,
                        "weights": [1, -2, 3, -4, 5, -6, 7, -8],
                        "scale": 0.1,
                        "zero_point": 0,
                    }
                ],
                quantized=True,
            )
            with self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))

    @unittest.skipIf(HAS_ONNX, "needs the onnx package to be absent")
    def test_info_onnx_without_onnx_package(self):
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.onnx")
            out = os.path.join(d, "o.q")
            with open(inp, "wb") as f:
                f.write(b"not a real onnx file")
            with self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out, "--info"])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))

    def test_output_validation_rejects_zero_weights(self):
        # A quantizer that emits all-zero weights must fail closed without
        # writing the output.
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.eni_model")
            out = os.path.join(d, "o.q")
            self._write_float_model(inp, [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01])
            with patch(
                "tools.quantize_model.quantize_weights",
                return_value=([0] * 8, 0.1, 0),
            ), self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))

    def test_failed_validation_leaves_a_pre_existing_output_untouched(self):
        # Nothing is written to args.output until validation has passed, so a
        # failure has no partial output to clean up. The only file the old
        # cleanup could remove was one that existed before the run -- a
        # previous good quantization, or whatever the user pointed -o at.
        cases = {
            # all-zero quantized weights against non-zero source
            "zero_weights": ([0] * 8, None),
            # dequantization drifting far beyond one scale step
            "bad_dequant": ([10] * 8, [999.0] * 8),
        }
        for name, (quantized, dequantized) in cases.items():
            with self.subTest(case=name):
                with tempfile.TemporaryDirectory() as d:
                    inp = os.path.join(d, "m.eni_model")
                    out = os.path.join(d, "production.q")
                    self._write_float_model(
                        inp, [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01]
                    )
                    precious = b"a previous good quantization"
                    with open(out, "wb") as f:
                        f.write(precious)

                    with ExitStack() as stack:
                        stack.enter_context(
                            patch(
                                "tools.quantize_model.quantize_weights",
                                return_value=(quantized, 0.1, 0),
                            )
                        )
                        if dequantized is not None:
                            stack.enter_context(
                                patch(
                                    "tools.quantize_model.dequantize_weights",
                                    return_value=dequantized,
                                )
                            )
                        cm = stack.enter_context(self.assertRaises(SystemExit))
                        main(["-i", inp, "-o", out])

                    self.assertNotEqual(cm.exception.code, 0)
                    self.assertTrue(
                        os.path.exists(out), "pre-existing output was deleted"
                    )
                    with open(out, "rb") as f:
                        self.assertEqual(f.read(), precious)

    def test_output_validation_rejects_bad_dequant(self):
        # Quantized weights whose dequantization drifts beyond one scale
        # step are a corrupt artifact: refuse to write.
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.eni_model")
            out = os.path.join(d, "o.q")
            self._write_float_model(inp, [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01])
            with patch(
                "tools.quantize_model.quantize_weights",
                return_value=([10] * 8, 0.1, 0),
            ), patch(
                "tools.quantize_model.dequantize_weights",
                return_value=[999.0] * 8,
            ), self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))


    def test_output_validation_rejects_error_between_half_and_full_scale(self):
        """Dequantized weights that drift more than half a scale step from
        the originals indicate a corrupted quantization.  Before the fix the
        tolerance was a full scale step, so errors between scale/2 and scale
        slipped through."""
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.eni_model")
            out = os.path.join(d, "o.q")
            src_weights = [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01]
            self._write_float_model(inp, src_weights)
            # scale=0.1 -> max allowed error is 0.05+eps.  Return
            # dequantized values that are 0.08 off: should fail.
            drifted = [w + 0.08 for w in src_weights]
            with patch(
                "tools.quantize_model.quantize_weights",
                return_value=([1] * 8, 0.1, 0),
            ), patch(
                "tools.quantize_model.dequantize_weights",
                return_value=drifted,
            ), self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))

    def test_small_scale_layer_rejects_error_above_half_scale(self):
        """The tolerance is relative to the layer scale.

        A fixed absolute epsilon swamps the half-scale bound on
        small-magnitude layers: at abs_max=1e-5 the scale is 7.87e-8, so a
        half-scale bound of 3.94e-8 sitting next to a fixed 1e-6 is 26x too
        loose and a badly corrupted layer is written out as valid (eNI#119,
        Sourcery review on #120).
        """
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.eni_model")
            out = os.path.join(d, "o.q")
            src_weights = [1e-5, -5e-6, 2.5e-6, 0.0, 1e-6, -1e-6, 8e-6, -3e-6]
            self._write_float_model(inp, src_weights)
            scale = 1e-5 / 127
            quantized = [int(round(w / scale)) for w in src_weights]
            # Drift every value by 5e-7: ~13x the half-scale bound, but
            # comfortably under a fixed 1e-6 epsilon.
            drifted = [q * scale + 5e-7 for q in quantized]
            with patch(
                "tools.quantize_model.quantize_weights",
                return_value=(quantized, scale, 0),
            ), patch(
                "tools.quantize_model.dequantize_weights",
                return_value=drifted,
            ), self.assertRaises(SystemExit) as cm:
                main(["-i", inp, "-o", out])
            self.assertNotEqual(cm.exception.code, 0)
            self.assertFalse(os.path.exists(out))

    def test_honest_quantization_accepted_across_magnitudes(self):
        """Tightening the bound must not reject real quantization.

        Guards the other direction: a genuine round-trip at magnitudes from
        1e-6 to 1e3 stays within scale * (0.5 + 1e-6).
        """
        for mag in (1e-6, 1e-5, 1e-3, 0.1, 1.0, 1000.0):
            with self.subTest(magnitude=mag):
                with tempfile.TemporaryDirectory() as d:
                    inp = os.path.join(d, "m.eni_model")
                    out = os.path.join(d, "o.q")
                    src_weights = [
                        mag, -mag, mag / 3, -mag / 7, mag * 0.9, 0.0, mag / 2, -mag / 11,
                    ]
                    self._write_float_model(inp, src_weights)
                    main(["-i", inp, "-o", out])
                    self.assertTrue(os.path.exists(out))

    def test_written_file_decodes_within_half_a_scale_step(self):
        """The guarantee must hold for the file, not just for memory.

        The model stores the scale as float32. Validating with a float64
        scale certifies a bound the consumer never sees: for weights
        [1.9999998807907104, 0.3543306887149811] the in-memory residual was
        0.499999925 * scale while decoding the written file gave
        0.500001183 * stored_scale (CodeRabbit on #120). quantize_weights
        now rounds the scale to float32 before quantizing, so the two agree.
        """
        import struct as _struct
        from tools.quantize_model import dequantize_weights, read_eni_model

        # _write_float_model writes a 4x2 layer, so every case is 8 weights.
        cases = [
            # CodeRabbit's pair, padded with values that do not raise abs_max.
            [1.9999998807907104, 0.3543306887149811, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0],
            [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01],
            [1e-5, -5e-6, 2.5e-6, 0.0, 1e-6, -1e-6, 8e-6, -3e-6],
            [1000.0, -999.5, 0.25, -0.125, 500.0, -250.0, 0.0, 1.0],
        ]
        for src_weights in cases:
            with self.subTest(weights=src_weights[:2]):
                with tempfile.TemporaryDirectory() as d:
                    inp = os.path.join(d, "m.eni_model")
                    out = os.path.join(d, "o.q")
                    self._write_float_model(inp, src_weights)
                    main(["-i", inp, "-o", out])

                    layer = read_eni_model(out)["layers"][0]
                    stored = layer["scale"]
                    # What the file holds is exactly what was validated.
                    self.assertEqual(
                        stored,
                        _struct.unpack("<f", _struct.pack("<f", stored))[0],
                    )
                    back = dequantize_weights(
                        layer["weights"], stored, layer["zero_point"]
                    )
                    worst = max(
                        abs(w - b) for w, b in zip(src_weights, back)
                    )
                    self.assertLessEqual(
                        worst,
                        stored * (0.5 + 1e-6),
                        f"decoded residual {worst / stored:.9f} * stored_scale",
                    )

    def test_zero_weight_layer_accepted_when_source_is_zero(self):
        """A layer whose source weights are all zero should not be rejected
        by _output_valid — the all-zero quantized output is correct."""
        with tempfile.TemporaryDirectory() as d:
            inp = os.path.join(d, "m.eni_model")
            out = os.path.join(d, "o.q")
            write_eni_model(
                inp,
                [
                    {
                        "name": "dense_0",
                        "input_size": 4,
                        "output_size": 2,
                        "activation": 1,
                        "weights": [0.1, -0.5, 0.9, -0.05, 0.33, 1.5, -1.2, 0.01],
                    },
                    {
                        "name": "bias_0",
                        "input_size": 2,
                        "output_size": 1,
                        "activation": 0,
                        "weights": [0.0, 0.0],
                    },
                ],
                quantized=False,
            )
            main(["-i", inp, "-o", out])
            self.assertTrue(os.path.exists(out))


if __name__ == "__main__":
    unittest.main()
