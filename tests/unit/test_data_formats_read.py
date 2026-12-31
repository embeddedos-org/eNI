"""Tests for the successful read paths of bindings/python/eni/data_formats.py.

test_data_formats_binding.py covers the library search, the struct layout
and every failure status of read_edf()/write_edf()/read_xdf() with a
stand-in library -- but that stand-in never fills the structs, so a
read_edf() that actually parses a header, channels, records and
annotations, and a read_xdf() that returns streams with samples, never
ran in the ``tests/`` coverage suite (eNI#798). The round trips through a
real libeni_common skip in CI because only a static library is built.

Here the stand-in behaves like the C library on success: it writes the
header/stream fields into the ctypes structs it is handed, fills the
sample buffers and reports how many samples it wrote. The assertions are
on the dicts the Python layer builds from that -- field mapping, string
decoding/stripping, record buffering, the short-read break, and slicing
the XDF buffer to samples_read rather than the allocated size.
"""
import importlib.util
import pathlib

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "bindings" / "python" / "eni" / "data_formats.py"


def _load_module():
    spec = importlib.util.spec_from_file_location(
        "eni_bindings_data_formats_read_for_test", str(MODULE_PATH))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


df = _load_module()


class FakeEdfLib:
    """libeni stand-in that fills the EDF structs like the C code does."""

    def __init__(self, annotation_status=0, dropped=0, fail_record=None):
        self.calls = []
        self.opened_path = None
        self.record_sizes = []
        self.annotation_status = annotation_status
        self.dropped = dropped
        self.fail_record = fail_record

    def eni_edf_open(self, edf_ref, c_path):
        self.calls.append("eni_edf_open")
        self.opened_path = c_path
        edf = edf_ref._obj
        hdr = edf.header
        hdr.patient = b" P1 "
        hdr.recording = b"rec-1"
        hdr.start_date = b"31.12.26"
        hdr.start_time = b"10.20.30"
        hdr.num_channels = 2
        hdr.record_duration = 0.5
        hdr.num_records = 3
        fp1, fp2 = hdr.channels[0], hdr.channels[1]
        fp1.label = b" Fp1 "
        fp1.physical_dim = b"uV"
        fp1.physical_min = -100.0
        fp1.physical_max = 100.0
        fp1.digital_min = -2048
        fp1.digital_max = 2047
        fp1.sample_rate = 256.0
        fp1.samples_per_record = 2
        fp2.label = b"Fp2"
        fp2.physical_dim = b"mV"
        fp2.physical_min = -1.0
        fp2.physical_max = 1.0
        fp2.digital_min = -128
        fp2.digital_max = 127
        fp2.sample_rate = 128.0
        fp2.samples_per_record = 1
        return 0

    def eni_edf_read_record(self, _edf_ref, rec_idx, buf, total):
        self.calls.append("eni_edf_read_record")
        self.record_sizes.append(total.value)
        if rec_idx.value == self.fail_record:
            return 5
        for i in range(total.value):
            buf[i] = rec_idx.value * 10 + i + 1
        return 0

    def eni_edf_read_annotations(self, edf_ref):
        self.calls.append("eni_edf_read_annotations")
        edf = edf_ref._obj
        edf.annotation_count = 2
        edf.dropped_count = self.dropped
        edf.annotations[0].onset = 1.5
        edf.annotations[0].duration = 0.25
        edf.annotations[0].text = b" blink "
        edf.annotations[1].onset = 2.0
        edf.annotations[1].duration = 0.0
        edf.annotations[1].text = b"stim"
        return self.annotation_status

    def eni_edf_close(self, _edf_ref):
        self.calls.append("eni_edf_close")
        return 0


@pytest.fixture
def edf_lib(monkeypatch):
    def install(**kwargs):
        lib = FakeEdfLib(**kwargs)
        monkeypatch.setattr(df, "_lib", lib)
        return lib
    return install


def test_read_edf_parses_header_channels_records_and_annotations(edf_lib):
    lib = edf_lib(fail_record=2)  # third record is a short read
    out = df.read_edf("rec.edf")

    assert lib.opened_path == b"rec.edf"
    assert out["header"] == {
        "patient": "P1",
        "recording": "rec-1",
        "start_date": "31.12.26",
        "start_time": "10.20.30",
        "num_channels": 2,
        "record_duration": 0.5,
        "num_records": 3,
        "channels": [
            {"label": "Fp1", "physical_dim": "uV",
             "physical_min": -100.0, "physical_max": 100.0,
             "digital_min": -2048, "digital_max": 2047,
             "sample_rate": 256.0, "samples_per_record": 2},
            {"label": "Fp2", "physical_dim": "mV",
             "physical_min": -1.0, "physical_max": 1.0,
             "digital_min": -128, "digital_max": 127,
             "sample_rate": 128.0, "samples_per_record": 1},
        ],
    }
    # Buffer is sized 2 + 1 samples; the failed third record ends the
    # list instead of appending a partial record or raising.
    assert lib.record_sizes == [3, 3, 3]
    assert out["records"] == [[1.0, 2.0, 3.0], [11.0, 12.0, 13.0]]
    assert out["annotations"] == [
        {"onset": 1.5, "duration": 0.25, "text": "blink"},
        {"onset": 2.0, "duration": 0.0, "text": "stim"},
    ]
    assert out["annotations_dropped"] == 0
    assert lib.calls == ["eni_edf_open"] + ["eni_edf_read_record"] * 3 + [
        "eni_edf_read_annotations", "eni_edf_close"]


def test_read_edf_annotation_overflow_keeps_parsed_annotations(edf_lib):
    lib = edf_lib(annotation_status=df.ENI_ERR_OVERFLOW, dropped=3)
    out = df.read_edf("rec.edf")
    assert [a["text"] for a in out["annotations"]] == ["blink", "stim"]
    assert out["annotations_dropped"] == 3
    assert lib.calls[-1] == "eni_edf_close"


def test_read_edf_without_samples_per_record_buffers_one_per_channel(
        edf_lib, monkeypatch):
    # A header whose channels declare 0 samples/record must still buffer
    # num_channels doubles per record, not a zero-length buffer.
    lib = edf_lib()

    real_open = lib.eni_edf_open

    def open_zero_samples(edf_ref, c_path):
        rc = real_open(edf_ref, c_path)
        for ch in edf_ref._obj.header.channels[:2]:
            ch.samples_per_record = 0
        edf_ref._obj.header.num_records = 1
        return rc

    monkeypatch.setattr(lib, "eni_edf_open", open_zero_samples)
    out = df.read_edf("rec.edf")
    assert lib.record_sizes == [2]
    assert out["records"] == [[1.0, 2.0]]


class FakeXdfLib:
    """libeni stand-in that fills the XDF stream table like the C code."""

    def __init__(self):
        self.calls = []
        self.opened_path = None
        self.read_requests = []

    def eni_xdf_open(self, xdf_ref, c_path):
        self.calls.append("eni_xdf_open")
        self.opened_path = c_path
        xdf = xdf_ref._obj
        xdf.stream_count = 2
        eeg, markers = xdf.streams[0], xdf.streams[1]
        eeg.stream_id = 7
        eeg.name = b" EEG "
        eeg.type = b"EEG"
        eeg.channel_count = 2
        eeg.nominal_srate = 256.0
        eeg.channel_format = b"float64"
        eeg.sample_count = 3
        markers.stream_id = 8
        markers.name = b"Markers"
        markers.type = b"Markers"
        markers.channel_count = 1
        markers.nominal_srate = 0.0
        markers.channel_format = b"string"
        markers.sample_count = 0
        return 0

    def eni_xdf_read_samples(self, _xdf_ref, stream_id, buf, max_samples,
                             samples_read_ref):
        self.calls.append("eni_xdf_read_samples")
        self.read_requests.append((stream_id.value, max_samples.value))
        if stream_id.value == 8:
            return 9  # this stream cannot be read
        for i, value in enumerate([1.5, -2.5, 3.5, 4.5]):
            buf[i] = value
        samples_read_ref._obj.value = 4
        return 0

    def eni_xdf_close(self, _xdf_ref):
        self.calls.append("eni_xdf_close")
        return 0


def test_read_xdf_returns_streams_with_samples_sliced_to_samples_read(
        monkeypatch):
    lib = FakeXdfLib()
    monkeypatch.setattr(df, "_lib", lib)
    out = df.read_xdf("rec.xdf")

    assert lib.opened_path == b"rec.xdf"
    # EEG buffer: 3 samples x 2 channels; Markers: max(0, 1) so the
    # buffer is never zero-length.
    assert lib.read_requests == [(7, 6), (8, 1)]
    assert out == {"streams": [
        {"stream_id": 7, "name": "EEG", "type": "EEG", "channel_count": 2,
         "nominal_srate": 256.0, "channel_format": "float64",
         "sample_count": 3,
         # 4 of the 6 buffered doubles were written; the zero padding
         # must not leak into the result.
         "samples": [1.5, -2.5, 3.5, 4.5]},
        {"stream_id": 8, "name": "Markers", "type": "Markers",
         "channel_count": 1, "nominal_srate": 0.0,
         "channel_format": "string", "sample_count": 0,
         # A failed sample read yields an empty list for that stream,
         # not an exception that loses the streams already read.
         "samples": []},
    ]}
    assert lib.calls == ["eni_xdf_open", "eni_xdf_read_samples",
                         "eni_xdf_read_samples", "eni_xdf_close"]
