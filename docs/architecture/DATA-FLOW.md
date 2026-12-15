# eNI: data flow

- Status: Proposed
- Last verified against: master at 8d4eb23
- Organisation design: EoS v10.2.1 (`.github/docs/ecosystem/`)

## Data objects and formats

No cross-repository contract (EC01 to EC19) defines an eNI data object today. The formats below are local to this repository unless an EC ID is given.

| Object | Format and definition | Producer | Consumer |
| --- | --- | --- | --- |
| Event | `eni_event_t`: id, version, type (intent, features, raw, control, feedback), timestamp, source, payload union; raw payload up to 4096 bytes ([`common/include/eni/event.h`](../../common/include/eni/event.h)) | Providers, decoders | Runtimes, feedback, connectors |
| Intent | Name (up to 64 bytes) and confidence ([`common/include/eni/event.h`](../../common/include/eni/event.h)) | Decoders, `simulator` provider | Filter, mapper, orchestrator, eIPC bridge |
| Feature set | Up to 32 named float features ([`common/include/eni/event.h`](../../common/include/eni/event.h)) | DSP | Decoders |
| Stimulation parameters | `eni_stim_params_t`: type, channel, amplitude, duration, frequency, pattern ([`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h)) | Feedback rules | Stimulation limit check, stimulator back end |
| Tool call | Tool name and key/value arguments ([`common/include/eni/tool_call.h`](../../common/include/eni/tool_call.h)) | Mapper, orchestrator | Policy engine, tool registry |
| NN model blob | `ENN1` header (magic, version, layer count, input and output size) followed by layers, read from memory by `eni_nn_load` ([`common/src/nn.c`](../../common/src/nn.c)) | Caller (no file loader in the CLI) | NN engine |
| `.eni_model` file | Magic `0x454E4931`, v1 float32 or v2 INT8, written by [`tools/quantize_model.py`](../../tools/quantize_model.py); a different header from the runtime `ENN1` blob ([`models/README.md`](../../models/README.md)) | Model tool | Not read by the C runtime |
| Neural data files | EDF+, BDF+, XDF and native ENI (`ENI1` magic, chunked, [`common/include/eni/eni_format.h`](../../common/include/eni/eni_format.h)) | Recorder, writers | Player, readers |
| User profile | JSON text with user ID, name, device ID, channel count, decoder model and calibration values ([`common/src/profile.c`](../../common/src/profile.c)) | `eni_profile_save` | `eni_profile_load` |
| Configuration | Key/value text or JSON (`.json` extension) with variant, mode, filter, policy, observability, DSP and decoder keys ([`common/src/config.c`](../../common/src/config.c)) | Operator | Runtimes |
| eIPC messages | Intent (name, confidence) and tool request through the eIPC C SDK (`eipc_client_send_intent`, `eipc_client_send_tool_request`), framed by eIPC (EC10 interim) ([`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c)) | eNI | eIPC peer |
| Stream packets | Timestamp, sequence and sample count, optional delta or RLE compression, sent over TCP ([`integrations/eipc_streaming/include/eni/eipc_stream.h`](../../integrations/eipc_streaming/include/eni/eipc_stream.h)) | eNI (optional) | Remote endpoint |
| GUI samples | JSON over a WebSocket at `/ws`; simulated data generated in Python ([`gui/backend/server.py`](../../gui/backend/server.py)) | GUI backend | Browser front end |
| Logs | Timestamped text lines to `stderr` or a configured stream ([`common/src/log.c`](../../common/src/log.c)) | All components | Operator |

## Flow diagram

```mermaid
flowchart LR
  SRC["Provider (simulator, eeg, neuralink, generic TCP)"] -->|"eni_event_t raw or intent"| NORM["Normalizer / stream bus"]
  FILE["EDF+ / BDF+ / XDF / ENI file"] -->|"player"| NORM
  NORM --> DSP["DSP (features)"]
  DSP --> DEC["Decoder (energy or NN)"]
  MODEL["ENN1 blob (memory)"] -.-> DEC
  DEC -->|"intent"| FILT["Filter / router"]
  FILT -->|"tool call"| POL["Policy engine"]
  POL -->|"allowed"| TOOL["Tool registry (local)"]
  FILT -->|"intent (optional)"| EIPC["eIPC bridge"]
  DEC -->|"intent"| FB["Feedback rules"]
  FB -->|"eni_stim_params_t"| LIM["Stimulation limit check"]
  LIM -->|"within limits"| STIM["stimulator_sim"]
  NORM -.->|"recorder"| OUT["Neural data file"]
  FILT -->|"event"| CONN["Framework connectors"]
```

The Min path is in [`min/src/service.c`](../../min/src/service.c) and the Framework path in [`framework/src/service.c`](../../framework/src/service.c). The limit check sits in [`common/src/feedback.c`](../../common/src/feedback.c) and [`framework/src/feedback.c`](../../framework/src/feedback.c).

## Persistence

- Neural data files are written by the recorder through a background flush thread ([`common/src/recorder.c`](../../common/src/recorder.c)) and by the format writers (`fopen(path, "wb")` in [`common/src/edf.c`](../../common/src/edf.c), [`common/src/bdf.c`](../../common/src/bdf.c), [`common/src/xdf.c`](../../common/src/xdf.c), [`common/src/eni_format.c`](../../common/src/eni_format.c)).
- User profiles are written as JSON files at a caller-supplied path ([`common/src/profile.c`](../../common/src/profile.c)).
- Configuration is read from a caller-supplied path ([`common/src/config.c`](../../common/src/config.c)).
- No database, no retention rule and no file layout convention is defined. Paths are chosen by the caller.

## Provenance and evidence records

- Data provenance: the event `source` field and timestamp travel with each event ([`common/include/eni/event.h`](../../common/include/eni/event.h)); the session holds a subject ID and metadata ([`common/src/session.c`](../../common/src/session.c)). No record links a recording to the source build, model or configuration.
- Evidence records (ADR-208): CI produces a coverage XML upload ([`.github/workflows/ci.yml`](../../.github/workflows/ci.yml), job `test-python`) and CTest output. No typed test receipt (EC06) is produced.
- Signed or attested artefacts (ADR-205): `release.yml` requests `id-token` and `attestations` permissions for a reusable workflow ([`.github/workflows/release.yml`](../../.github/workflows/release.yml)); see [EXECUTION-FLOW.md](EXECUTION-FLOW.md#build-test-and-release-flow) for why no attestation is produced today.

## Current state

- All data at rest or in motion inside eNI is in local formats. The only organisation-framed channel is the optional eIPC bridge.
- Two model formats exist: the runtime `ENN1` blob and the tool's `.eni_model` file, with different magic numbers ([`models/README.md`](../../models/README.md)).
- The `eipc_streaming` integration uses its own TCP framing and does not link the eIPC SDK ([`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt)), although its name and header comment ("Real-time neural data streaming to cloud/edge") suggest eIPC.

## Target state (v10.2.1)

- Biosignal data is "separately authorized data" with a stated intended use (architecture.md, ownership table). Recordings and profiles carry the authorization and intended-use reference with them.
- Request and result messages leaving eNI use the EC10 envelope (identity, epoch, sequence, timestamp, freshness, units, quality, command and result ID); eIPC framing is interim until OD-4.
- Status codes crossing a repository boundary are namespaced (EC17).
- Model blobs consumed for inference follow the EC11 model bundle (digest, format, preprocessing, runtime, rights; signature verified on load) once EI20 decides whether eNI's engine is in scope.
- Test evidence is recorded as typed receipts (EC06, ADR-208, EI04).

## Gaps

| Gap | Evidence | Tracked by |
| --- | --- | --- |
| No contract row defines eNI's biosignal frames, intent events or stimulation commands, although the eai-edge profile declares an "ENI -> EIPC -> eAI" dataflow | [`common/include/eni/event.h`](../../common/include/eni/event.h), [`common/include/eni/stimulator.h`](../../common/include/eni/stimulator.h); contract index has no eNI row; embeddedos-stack `manifests/eai-edge.yml` `dataflow` block | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| Two incompatible model formats (`ENN1` runtime blob and `.eni_model` tool output) and no EC11 binding | [`models/README.md`](../../models/README.md), [`common/src/nn.c`](../../common/src/nn.c), [`tools/quantize_model.py`](../../tools/quantize_model.py) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| `eipc_streaming` does not use eIPC framing; the design names eIPC as the interim framing for EC10 | [`integrations/eipc_streaming/CMakeLists.txt`](../../integrations/eipc_streaming/CMakeLists.txt), [`integrations/eipc_streaming/src/eipc_stream.c`](../../integrations/eipc_streaming/src/eipc_stream.c) | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| eNI hands the eIPC SDK only an intent name and confidence; the eIPC header adds service ID and sequence (eIPC `sdk/c/src/eipc_client.c`), but eNI supplies no epoch, units, quality or command and result ID that EC10 lists | [`common/src/eipc_bridge.c`](../../common/src/eipc_bridge.c); EC10 minimum semantics | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No authorization or intended-use reference is attached to recordings or profiles | [`common/src/recorder.c`](../../common/src/recorder.c), [`common/src/profile.c`](../../common/src/profile.c); architecture.md ownership table | [eNI#137](https://github.com/embeddedos-org/eNI/issues/137) |
| No typed test receipts | [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) | EI04 ([EoSim#191](https://github.com/embeddedos-org/EoSim/issues/191)) |
