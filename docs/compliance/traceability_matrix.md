# Requirements Traceability Matrix — eni

## Format: Requirement -> Design -> Implementation -> Test

The requirements are the functions that the root `README.md` lists under "What it
does". Paths are relative to the repository root. This is a selection, not a complete
requirements list.

| Req ID | Requirement | Interface | Source File | Test Case |
|--------|-------------|-----------|-------------|-----------|
| ENI-01 | Provider contract; simulated EEG source | `common/include/eni/provider_contract.h` | `providers/eeg/eeg.c` | `tests/test_provider_eeg.c`: `test_eeg_provider_vtable`, `test_eeg_connect_rejects_invalid` |
| ENI-02 | FFT, power spectral density and feature extraction | `common/include/eni/dsp.h` | `common/src/dsp.c` | `tests/test_dsp.c`: `test_fft_known_sine`, `test_psd`, `test_feature_extraction` |
| ENI-03 | Intent decoding from signal features | `common/include/eni/decoder.h` | `common/src/decoder.c` | `tests/test_decoder.c`: `test_energy_decoder_idle`, `test_nn_decoder_fallback` |
| ENI-04 | NN inference; refusal of malformed models | `common/include/eni/nn.h` | `common/src/nn.c` | `tests/test_nn.c`: `test_nn_load_bad_magic`, `test_nn_forward_identity` |
| ENI-05 | Stimulation limits: amplitude, interval, daily count | `common/include/eni/stim_safety.h` | `common/src/stim_safety.c` | `tests/test_stim_safety.c`: `test_safety_check_absolute_exceed`, `test_safety_rate_limit`, `test_safety_daily_count` |
| ENI-06 | EDF+ recording that reads back | `common/include/eni/edf.h` | `common/src/edf.c` | `tests/test_data_formats.c`: `test_edf_write_read_roundtrip` |
| ENI-07 | Session lifecycle and calibration | `common/include/eni/session.h`, `common/include/eni/calibration.h` | `common/src/session.c`, `common/src/calibration.c` | `tests/test_session_calibration.c`: `test_session_lifecycle`, `test_calibration_pipeline` |
| ENI-08 | Policy decision before a tool runs | `common/include/eni/policy.h` | `common/src/policy.c` | `tests/test_policy.c`: `test_policy_evaluate_deny`, `test_policy_default_deny` |
| ENI-09 | Bounded reconnect delay | `common/include/eni/recovery.h` | `common/src/recovery.c` | `tests/test_recovery.c`: `test_delay_never_exceeds_max` |
| ENI-10 | Event delivery between threads | `framework/include/eni_fw/stream_bus.h` | `framework/src/stream_bus.c` | `tests/test_stream_bus_extended.c`: `test_bus_concurrent_producers` |
| ENI-11 | Threads, mutexes and condition variables | `platform/include/eni_platform/platform.h` | `platform/linux/platform_linux.c`, `platform/macos/platform_macos.c`, `platform/windows/platform_windows.c` | `tests/test_platform_extended.c`: `test_condvar_wait_signal`, `test_mutex_trylock` |
