# eNI: data flow

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

No cross-repository contract (EC01 to EC19) defines an eNI data object today ([eNI#132](https://github.com/embeddedos-org/eNI/issues/132), EI29). The formats below are local to this repository unless an EC ID is given.

In-memory objects (C):

| Object | Format and definition | Producer | Consumer |
| --- | --- | --- | --- |
| Event | `eni_event_t`: id, version, type (intent, features, raw, control, feedback), timestamp (`eni_timestamp_t`, seconds and nanoseconds), source (64 bytes), payload union; raw payload up to 4096 bytes ([`common/include/eni/event.h`](../../common/include/eni/event.h), [`common/include/eni/types.h`](../../common/include/eni/types.h)) | Providers, decoders | Runtimes, feedback, connectors |
| Intent | Name (up to 64 bytes) and confidence ([`common/include/eni/event.h`](../../common/include/eni/event.h)) | Decoders, `simulator` provider | Filter, mapper, orchestrator, eIPC bridge |
| Feature set (event) | Up to 32 named float features ([`common/include/eni/event.h`](../../common/include/eni/event.h)) | DSP | Decoders |
| DSP feature vector | `eni_dsp_features_t`: five band powers, total power, spectral entropy, Hjorth activity, mobility, complexity ([`common/include/eni/dsp.h`](../../common/include/eni/dsp.h)) | `eni_dsp_extract_features` | `energy` and `nn` decoders |
| Decode result | Up to 16 ranked intents and a best index ([`common/include/eni/decoder.h`](../../common/include/eni/decoder.h)) | Decoders | Min and Framework decoder stages |
| Stimulation parameters | `eni_stim_params_t`: type (visual, auditory, haptic, neural, tACS, tDCS), channel, amplitude, duration, frequency, pattern ([`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h), [`common/include/eni/types.h`](../../common/include/eni/types.h)) | Feedback rules | Stimulation limit check, stimulator back end |
| Tool call and result | Tool name, up to 16 key/value arguments; result buffer up to 4096 bytes ([`common/include/eni/tool_call.h`](../../common/include/eni/tool_call.h)) | Mapper, orchestrator | Policy engine, tool registry |
| Audit entry | `eni_fw_audit_entry_t`: timestamp, action (the intent name), source and result status, in a ring of 512 entries ([`framework/include/eni_fw/observability.h`](../../framework/include/eni_fw/observability.h)) | Framework service | `eni_fw_observability_dump_audit` |

Model formats:

| Format | Definition | Producer | Consumer |
| --- | --- | --- | --- |
| `ENN1` blob | Magic `0x454E4E31`, version, layer count, input and output size, then layers; read from memory by `eni_nn_load` ([`common/src/nn.c`](../../common/src/nn.c), [`common/include/eni/nn.h`](../../common/include/eni/nn.h)) | Caller (no file loader) | NN engine |
| `.eni_model` file | Magic `0x454E4931`, v1 float32 or v2 INT8 ([`tools/quantize_model.py`](../../tools/quantize_model.py), [`models/README.md`](../../models/README.md)) | Model tool | Not read by the C runtime |
| ONNX file | Protobuf subset parsed by the unwired [`common/nn/src/onnx_loader.c`](../../common/nn/src/onnx_loader.c); loaded through `onnxruntime` by the Python SDK `NNModel.load` ([`sdk/python/eni/core.py`](../../sdk/python/eni/core.py)) | External | Python SDK; no built C path |
| TFLite FlatBuffer | Header parsed by the unwired [`common/tinyml/src/tflite_micro_bridge.c`](../../common/tinyml/src/tflite_micro_bridge.c) | External | No built path |
| Online-learning checkpoint | Buffer written and read by `eni_ol_save_checkpoint` and `eni_ol_load_checkpoint` (unwired, [`common/nn/src/online_learning.c`](../../common/nn/src/online_learning.c)) | Online learner | Online learner |

Files and wire formats:

| Object | Format and definition | Producer | Consumer |
| --- | --- | --- | --- |
| Neural data files | EDF+, BDF+, XDF and native ENI (`ENI1` magic, version 1, chunks header, channel, data, event, meta; [`common/include/eni/eni_format.h`](../../common/include/eni/eni_format.h)) | Recorder, writers | Player, readers, Python binding `read_edf`, `read_xdf` ([`bindings/python/eni/data_formats.py`](../../bindings/python/eni/data_formats.py)) |
| User profile | JSON text with user ID, name, device ID, channel count, decoder model and per-channel gains, offsets and impedance baseline ([`common/src/profile.c`](../../common/src/profile.c)) | `eni_profile_save` | `eni_profile_load` |
| Configuration | Key/value text or JSON (`.json` extension) with keys such as `variant`, `mode`, `confidence_threshold`, `debounce_ms`, `default_deny`, `metrics`, `audit`, `trace`, `max_providers`, and `dsp` and `decoder` sections (`epoch_size`, `sample_rate`, `artifact_threshold`, `model_path`, `num_classes`) ([`common/src/config.c`](../../common/src/config.c)) | Operator | Runtimes |
| eIPC messages (EC10 interim) | Intent (name, confidence) and tool request (name, key/value arguments) through `eipc_client_send_intent` and `eipc_client_send_tool_request` ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)) | eNI | eIPC peer |
| Stream packets | Packed header with timestamp, sequence and sample count, optional delta or RLE compression, over TCP ([`integrations/eipc_streaming/include/eni/eipc_stream.h`](../../integrations/eipc_streaming/include/eni/eipc_stream.h)) | eNI (optional) | Remote endpoint |
| ROS 2 messages | `NeuralIntent` (label, confidence, class ID, timestamp, channel count) on `/eni/intent`; `NeuralSignal` (samples, channel count, timestamp, sample rate, provider name) on `/eni/signal`; `std_msgs/String` on `/eni/feedback` ([`integrations/ros2/msg/`](../../integrations/ros2/msg/), [`integrations/ros2/src/eni_ros2_node.c`](../../integrations/ros2/src/eni_ros2_node.c)) | eNI (optional) | ROS 2 graph |
| Generic provider input | Raw bytes from a TCP `host:port`, copied into raw events ([`providers/generic/generic.c`](../../providers/generic/generic.c)) | External source | Runtimes |
| GUI samples | JSON over a WebSocket at `/ws`, 30 frames per second, simulated in Python ([`gui/backend/server.py`](../../gui/backend/server.py)) | GUI backend | Browser front end |
| Logs | Timestamped text lines to `stderr` or a configured stream ([`common/src/log.c`](../../common/src/log.c)) | All components | Operator |

## Flow diagram

```mermaid
flowchart LR
  SRC["Provider (simulator, eeg, neuralink, generic TCP)"] -->|"eni_event_t raw or intent"| NORM["Normalizer / stream bus"]
  FILE["EDF+ / BDF+ / XDF / ENI file"] -->|"player"| NORM
  NORM --> DSP["DSP (eni_dsp_features_t)"]
  DSP --> DEC["Decoder (energy or nn)"]
  MODEL["ENN1 blob (memory)"] -.-> DEC
  DEC -->|"intent"| FILT["Filter / router"]
  FILT -->|"tool call"| POL["Policy engine"]
  POL -->|"allowed"| TOOL["Tool registry (local effector)"]
  FILT -->|"intent (optional)"| EIPC["eIPC bridge"]
  DEC -->|"intent"| FB["Feedback rules"]
  FB -->|"eni_stim_params_t"| LIM["Stimulation limit check"]
  LIM -->|"within limits"| STIM["stimulator_sim"]
  NORM -.->|"recorder"| OUT["Neural data file"]
  FILT -->|"event"| CONN["Framework connectors"]
  FILT -->|"audit"| AUD["Audit ring (memory)"]
```

The Min path is in [`min/src/service.c`](../../min/src/service.c) and the Framework path in [`framework/src/service.c`](../../framework/src/service.c). The limit check sits in [`common/src/feedback.c`](../../common/src/feedback.c) and [`framework/src/feedback.c`](../../framework/src/feedback.c).

## Flow-matrix rows eNI takes part in

The baseline [flow matrix](https://github.com/embeddedos-org/.github/blob/master/docs/ecosystem/baseline/flow-matrix.csv) defines flows F01 to F34 between zones Z0 to Z6 (ADR-207). The matrix has no row that names eNI or biosignal data, and the design does not assign eNI components to zones ([eNI#133](https://github.com/embeddedos-org/eNI/issues/133), EI30). The rows below are this set's mapping from eNI's code paths to the matrix, so that the required authority and the negative acceptance are visible; the zone of each eNI path is an assumption until EI30 decides it. "Required control" means the design requires the deny; the evidence for it is a negative test that does not exist yet.

| Flow | Source to destination (matrix) | eNI path | Required authority or constraint (matrix) | Negative acceptance (matrix) | eNI today |
| --- | --- | --- | --- | --- | --- |
| flow F01 | Z0 capture to Z0 control (data) | Provider poll to normalizer, with per-channel calibration from the profile | Validated sample, calibration, clock | Reject invalid or stale; protective fallback | Partial: calibration exists ([`common/src/calibration.c`](../../common/src/calibration.c)); input is synthetic; no test in this repository exercises the reject-and-fallback acceptance |
| flow F02 | Z0 control to Z0 output driver (control) | Feedback controller to stimulator ops | Single output owner; limits and protection | Deny other bus masters; watchdog or fault test | Partial: one stimulator per controller and a limit check ([`common/src/feedback.c`](../../common/src/feedback.c)); output simulated; no watchdog or fault test for this path |
| flow F03 | Z0 protection to Z0 output stage (protective) | None | Function-specific protection and override, independent path as required | Common-cause and stop or fallback test | Not implemented; simulated output only ([eNI#131](https://github.com/embeddedos-org/eNI/issues/131)) |
| flow F04 | Z0 capture to Z3 inference worker (data) | Provider events to DSP and decoder in the same process | Scope, lifetime, no write to controller memory | Deny invalid handles and stale completion | Partial: events are copied by value ([`min/src/service.c`](../../min/src/service.c)); no process boundary; zone not placed |
| flow F05 | Z0 device publisher to Z2 broker/eventd (event) | eIPC bridge intent; stream packets | ACL, schema, epoch, freshness | Broker loss, duplicate, malformed event | Partial: HMAC key and service ID are passed to the eIPC SDK; eNI's payload carries no schema version, epoch or freshness field ([eNI#137](https://github.com/embeddedos-org/eNI/issues/137)) |
| flow F07 | Z2 workflowd to Z1 trustd (authorize) | eNI policy evaluation before tool execution | Task or agent identity and exact args or expected state | Deny changed args or revoked capability | Not placed: eNI evaluates its own policy rules ([`common/src/policy.c`](../../common/src/policy.c)); whether it defers to eFlow and eSec is undecided ([eNI#134](https://github.com/embeddedos-org/eNI/issues/134)) |
| flow F08 | Z2 operator API or workflowd to Z2 deviced (request) | Tool registry execution of a mapped intent | Current decision and allowed operation | Reject unauthorized or expired request | Not placed: the CLI effector is local and simulated ([`cli/main.c`](../../cli/main.c)); [eNI#134](https://github.com/embeddedos-org/eNI/issues/134) |
| flow F15 | Z3 model worker to Z2 aid/eventd (observation) | Decoded intent event | Model and version, quality, status, no authority | Mock or invalid output rejected | Partial: the intent carries name and confidence only; the `nn` decoder can report a heuristic result (EI28) |
| flow F17 | Z2/Z1 authorized producer to Z1 auditd (audit) | Framework audit ring | Correlation IDs, bounded redacted record | Deny deletion and unbounded log pressure | Partial: bounded ring of 512 in memory, no correlation ID, no organisation sink ([`framework/src/observability.c`](../../framework/src/observability.c)) |
| flow F24 | Z5 CI to Z5 independent signer (candidate/evidence) | Tag-triggered release workflows | Source digest, tests, role separation | Unapproved candidate rejected; no key export | Not implemented ([`.github/workflows/release.yml`](../../.github/workflows/release.yml); EI18, EB:B13) |
| flow F25 | Z5 independent signer to Z6 artifact service (release) | GitHub release of a source tarball | Signed manifest and actual artifact digest | Consumer verification failure | Not implemented: `ci.yml` job `release` publishes an unsigned tarball ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml)) |
| flow F28 (forbidden) | Z3 any to Z0 output or driver | Decoder or NN output toward a stimulator | DENY | Direct access negative test | Required control; see [SECURITY-ARCHITECTURE](SECURITY-ARCHITECTURE.md#forbidden-flows-f28-to-f34-required-controls) |
| flow F29 (forbidden) | Z3 any to Z1 key export or audit delete | Any eNI path toward keys or audit records | DENY | No raw keys or audit deletion | Required control |
| flow F30 (forbidden) | Z2 ordinary or Z3 any to Z4 activation or slot write | None in eNI | DENY | No maintenance access without separate role | Not applicable; eNI has no update path |
| flow F31 (forbidden) | Z5 coding agent or CI identity to Z5 production signing key | eNI workflows | DENY | Self-sign or self-approve attempt rejected | Required control |
| flow F32 (forbidden) | Z6 cloud or fleet to Z0 actuator | Inbound network data toward stimulation | DENY | Remote command bypass fails | Required control |
| flow F33 (forbidden) | Z3 model worker to arbitrary network or device node | Inference code, and the network clients held in the same repository | DENY unless explicit separate provider or accelerator contract | Sandbox negative test | Required control |
| flow F34 (forbidden) | MQTT any topic to Z0 raw actuation | Any message-bus input toward stimulation | DENY without authenticated ingress checks | Broker ACK or retained command is not permission | Required control |

Flows F06, F09 to F14, F16, F18 to F23, F26 and F27 have no eNI path: eNI has no operator API, no device link to a gateway controller, no state store, no agent, no media worker, no update path, no fleet link, no enterprise connector and no provisioning role.

## Persistence

- Neural data files are written by the recorder through a background flush thread ([`common/src/recorder.c`](../../common/src/recorder.c)) and by the format writers (`fopen(path, "wb")` in [`common/src/edf.c`](../../common/src/edf.c), [`common/src/bdf.c`](../../common/src/bdf.c), [`common/src/xdf.c`](../../common/src/xdf.c), [`common/src/eni_format.c`](../../common/src/eni_format.c)).
- User profiles are written as JSON files at a caller-supplied path ([`common/src/profile.c`](../../common/src/profile.c)).
- Configuration is read from a caller-supplied path ([`common/src/config.c`](../../common/src/config.c)).
- `.eni_model` files are written by [`tools/quantize_model.py`](../../tools/quantize_model.py) at a caller-supplied path.
- The framework audit ring and metrics live in memory only ([`framework/src/observability.c`](../../framework/src/observability.c)).
- No database, no retention rule and no file layout convention is defined. Paths are chosen by the caller.

## Provenance and evidence records

- Data provenance: the event `source` field and timestamp travel with each event ([`common/include/eni/event.h`](../../common/include/eni/event.h)); the session holds a subject ID and metadata ([`common/src/session.c`](../../common/src/session.c)); the native format has a meta chunk ([`common/include/eni/eni_format.h`](../../common/include/eni/eni_format.h)). No record links a recording to the source build, model or configuration.
- Evidence records (ADR-208): CI produces a coverage XML upload ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), job `test-python`) and CTest output. No typed test receipt (EC06) is produced. The committed [`Testing/Temporary/LastTest.log`](../../Testing/Temporary/LastTest.log) is not tied to any commit and is not evidence.
- Signed or attested artefacts (ADR-205): `release.yml` requests `id-token` and `attestations` permissions for a reusable workflow ([`.github/workflows/release.yml`](../../.github/workflows/release.yml)); see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow) for why no attestation is produced today.

## Current state

- All data at rest or in motion inside eNI is in local formats. The only organisation-framed channel is the optional eIPC bridge.
- Three model paths exist with different formats: the runtime `ENN1` blob, the tool's `.eni_model` file and ONNX through `onnxruntime` in the Python SDK; two more are parsed only by unwired sources (ONNX in C, TFLite).
- The `eipc_streaming` integration uses its own TCP framing and does not link the eIPC SDK ([`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt)).
- The ROS 2 node publishes intent and signal messages whose fields differ from `eni_event_t` (for example a class ID and a single 64-bit timestamp instead of `eni_timestamp_t`).

## Target state (v10.2.1)

- Biosignal data is "separately authorized data" with a stated intended use (architecture.md, ownership table). Recordings and profiles carry the authorization and intended-use reference with them.
- Request and result messages leaving eNI use the EC10 envelope (identity, epoch, sequence, timestamp, freshness, units, quality, command and result ID); eIPC framing is interim until OD-4.
- Timestamps that cross a repository boundary follow EC18 (clock source, uncertainty, epoch, monotonic counter).
- Status codes crossing a repository boundary are namespaced (EC17).
- Model blobs consumed for inference follow the EC11 model bundle (digest, format, preprocessing, runtime, rights; signature verified on load) once EI20 decides whether eNI's engine is in scope.
- Every flow in the table above that eNI takes part in has the matrix's required authority and a negative test for its negative acceptance (V1003; end-to-end-flow.md stage 10 evidence lane).
- Test evidence is recorded as typed receipts (EC06, ADR-208, EI04).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No contract row defines eNI's biosignal frames, intent events or stimulation commands, although the eai-edge profile declares an "ENI -> EIPC -> eAI" dataflow; the ROS 2 messages and stream packets are further unlisted representations of the same data | [`common/include/eni/event.h`](../../common/include/eni/event.h), [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h), [`integrations/ros2/msg/`](../../integrations/ros2/msg/); embeddedos-stack `manifests/eai-edge.yml` `dataflow` block | [eNI#132](https://github.com/embeddedos-org/eNI/issues/132) |
| Incompatible model formats (`ENN1` runtime blob, `.eni_model` tool output, ONNX in the Python SDK) and no EC11 binding | [`models/README.md`](../../models/README.md), [`common/src/nn.c`](../../common/src/nn.c), [`tools/quantize_model.py`](../../tools/quantize_model.py), [`sdk/python/eni/core.py`](../../sdk/python/eni/core.py) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| `eipc_streaming` does not use eIPC framing; the design names eIPC as the interim framing for EC10 | [`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt), [`integrations/eipc_streaming/src/eipc_stream.c`](../../integrations/eipc_streaming/src/eipc_stream.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| eNI hands the eIPC SDK only an intent name and confidence; it supplies no epoch, units, quality or command and result ID that EC10 lists | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c); EC10 minimum semantics | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No authorization or intended-use reference is attached to recordings or profiles | [`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/profile.c`](../../common/src/profile.c); architecture.md ownership table | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| The flow matrix has no row for biosignal acquisition, decoding or stimulation, so none of the eNI paths above has a design-assigned authority | flow-matrix.csv; table above | tracked in [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) ([README gap 3](README.md#gaps)) |
| No typed test receipts | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI04 ([EoSim#191](https://github.com/embeddedos-org/EoSim/issues/191)) |
