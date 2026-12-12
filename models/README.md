# eNI Models Directory

Model format notes for eNI neural decoders. No model files are shipped in this directory yet.

## Supported Formats

| Format | Extension | Description |
|--------|-----------|-------------|
| eNI Native | `.eni_model` | Binary format with magic `0x454E4931`, contains layer definitions + weights; read and written by `tools/quantize_model.py` (v1 float32, v2 INT8). The C runtime loader `eni_nn_load()` (`common/src/nn.c`) uses a different header, magic `0x454E4E31` ("ENN1") |
| ONNX | `.onnx` | Planned, not built: a parser exists in `common/nn/src/onnx_loader.c`, but no CMake target compiles it; `ENI_ONNX_ENABLED` is only printed in the configure summary |
| TFLite | `.tflite` | Planned, not built: a TFLite Micro bridge exists in `common/tinyml/`, but that directory is not added to the build; `ENI_BUILD_TFLITE` is only printed in the configure summary |

## ONNX Supported Operators

Planned. The unbuilt ONNX parser (`common/nn/src/onnx_loader.c`) recognises these operator names; any other operator fails `eni_onnx_validate()`:

- `Gemm`, `MatMul`
- `Conv`
- `Relu`, `Sigmoid`, `Tanh`
- `Softmax`
- `BatchNormalization`
- `Flatten`
- `MaxPool`, `AveragePool`
- `LSTM`
- `Add`

## Quantization

Use `tools/quantize_model.py` to convert a float32 `.eni_model` (v1) to INT8 (v2). ONNX input is refused (only `--info` works, and it needs the `onnx` package). `--calibration-data` is accepted but not used yet.

```bash
python tools/quantize_model.py --input model.eni_model --output model_int8.eni_model
```

## Model Size Constraints

For MCU targets (ARM Cortex-M4, RISC-V), models must fit within:

- **Max weights**: 16384 floats (64KB) — see `ENI_NN_MAX_WEIGHTS`
- **Max layers**: 16 — see `ENI_NN_MAX_LAYERS`

## Example Models

- `example_intent_classifier.onnx` — Tiny 3-layer MLP for 7-class intent classification (planned)
