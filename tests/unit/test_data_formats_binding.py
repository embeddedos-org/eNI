"""Tests for bindings/python/eni/data_formats.py.

The bindings call libeni_common through ctypes, so two things decide whether
they work at all: that the shared library is found, and that every
ctypes.Structure has exactly the layout of the C struct it mirrors. A field in
the wrong place does not fail loudly: the C code writes past or short of where
Python reads, and the values come back shifted.

The module is loaded from its file under its own name: the root package is
also called ``eni``, so a plain ``import eni.data_formats`` would find the
wrong one.

What runs where:
- search order, the missing-library error and the error handling around the C
  calls use stand-ins for the library and always run;
- the field layout is compared with the C headers parsed as text (always
  runs) and with offsetof()/sizeof() from a C compiler (skipped when no C
  compiler is on PATH);
- the EDF/XDF round trips need a built shared libeni_common where
  ``_find_libeni()`` looks for it, and skip otherwise. The repository builds
  only a static library, so they skip in CI.
"""
import ctypes
import importlib.util
import os
import pathlib
import re
import shutil
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "bindings" / "python" / "eni" / "data_formats.py"
INCLUDE = ROOT / "common" / "include" / "eni"


def _load_module():
    spec = importlib.util.spec_from_file_location(
        "eni_bindings_data_formats_for_test", str(MODULE_PATH))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


df = _load_module()


# ---------------------------------------------------------------------------
# Library search
# ---------------------------------------------------------------------------

LIB_NAMES = {
    "Linux": "libeni_common.so",
    "Darwin": "libeni_common.dylib",
    "Windows": "eni_common.dll",
}


def _expected_dirs(module_file):
    root = pathlib.Path(module_file).parent.parent.parent.parent
    return [
        root / "build" / "common",
        root / "build" / "release" / "common",
        pathlib.Path("/usr/local/lib"),
        pathlib.Path("/usr/lib"),
    ]


@pytest.fixture
def probe(monkeypatch):
    """Record every path _find_libeni() checks; report the chosen ones as present."""
    checked = []
    present = set()

    def fake_exists(self):
        checked.append(self)
        return self in present

    monkeypatch.setattr(pathlib.Path, "exists", fake_exists)
    find_calls = []

    def fake_find_library(name):
        find_calls.append(name)
        return None

    monkeypatch.setattr(df.ctypes.util, "find_library", fake_find_library)
    return checked, present, find_calls


@pytest.mark.parametrize("system", sorted(LIB_NAMES))
def test_find_checks_the_four_directories_in_order_then_find_library(
        monkeypatch, probe, system):
    checked, _present, find_calls = probe
    monkeypatch.setattr(df.platform, "system", lambda: system)

    assert df._find_libeni() is None

    name = LIB_NAMES[system]
    assert checked == [d / name for d in _expected_dirs(df.__file__)]
    assert find_calls == ["eni_common"]


def test_find_uses_the_linux_name_on_an_unknown_system(monkeypatch, probe):
    checked, _present, _calls = probe
    monkeypatch.setattr(df.platform, "system", lambda: "Plan9")

    df._find_libeni()

    assert checked and all(p.name == "libeni_common.so" for p in checked)


def test_find_looks_in_the_build_tree_next_to_the_package(monkeypatch, probe):
    # bindings/python/eni/data_formats.py -> <repo>/build/common
    checked, _present, _calls = probe
    monkeypatch.setattr(df.platform, "system", lambda: "Linux")

    df._find_libeni()

    assert checked[0] == ROOT / "build" / "common" / "libeni_common.so"


@pytest.mark.parametrize("hit", range(4))
def test_find_returns_the_first_directory_that_has_the_library(
        monkeypatch, probe, hit):
    checked, present, find_calls = probe
    monkeypatch.setattr(df.platform, "system", lambda: "Linux")
    dirs = _expected_dirs(df.__file__)
    # Present in the chosen directory and in every later one
    present.update(d / "libeni_common.so" for d in dirs[hit:])

    found = df._find_libeni()

    assert found == str(dirs[hit] / "libeni_common.so")
    assert len(checked) == hit + 1, "kept searching after a hit"
    assert find_calls == [], "fell back to find_library after a hit"


def test_find_falls_back_to_find_library(monkeypatch, probe):
    _checked, _present, _calls = probe
    monkeypatch.setattr(df.platform, "system", lambda: "Linux")
    monkeypatch.setattr(df.ctypes.util, "find_library",
                        lambda name: "libeni_common.so.0" if name == "eni_common" else None)

    assert df._find_libeni() == "libeni_common.so.0"


def test_find_with_a_real_file_in_a_build_tree(monkeypatch, tmp_path):
    # No patched Path.exists: a file on disk in <root>/build/release/common
    fake_module = tmp_path / "bindings" / "python" / "eni" / "data_formats.py"
    lib_dir = tmp_path / "build" / "release" / "common"
    lib_dir.mkdir(parents=True)
    (lib_dir / "libeni_common.so").write_bytes(b"")
    monkeypatch.setattr(df, "__file__", str(fake_module))
    monkeypatch.setattr(df.platform, "system", lambda: "Linux")
    monkeypatch.setattr(df.ctypes.util, "find_library", lambda name: None)

    assert df._find_libeni() == str(lib_dir / "libeni_common.so")

    # The debug tree comes first once it has the library too
    (tmp_path / "build" / "common").mkdir()
    (tmp_path / "build" / "common" / "libeni_common.so").write_bytes(b"")
    assert df._find_libeni() == str(tmp_path / "build" / "common" / "libeni_common.so")


def test_missing_library_raises_oserror_and_is_not_cached(monkeypatch):
    monkeypatch.setattr(df, "_lib", None)
    monkeypatch.setattr(df, "_find_libeni", lambda: None)

    def no_load(path):
        raise AssertionError("CDLL called without a path")

    monkeypatch.setattr(df.ctypes, "CDLL", no_load)

    with pytest.raises(OSError, match="libeni_common"):
        df._get_lib()
    assert df._lib is None

    # Every public entry point goes through _get_lib() before touching a file
    with pytest.raises(OSError, match="libeni_common"):
        df.read_edf("x.edf")
    with pytest.raises(OSError, match="libeni_common"):
        df.write_edf("x.edf", {"num_channels": 0, "channels": []}, [])
    with pytest.raises(OSError, match="libeni_common"):
        df.read_xdf("x.xdf")


def test_library_is_loaded_once_and_cached(monkeypatch):
    monkeypatch.setattr(df, "_lib", None)
    finds = []
    monkeypatch.setattr(df, "_find_libeni", lambda: finds.append(1) or "/x/libeni_common.so")
    loads = []
    sentinel = object()

    def fake_cdll(path):
        loads.append(path)
        return sentinel

    monkeypatch.setattr(df.ctypes, "CDLL", fake_cdll)

    assert df._get_lib() is sentinel
    assert df._get_lib() is sentinel
    assert loads == ["/x/libeni_common.so"]
    assert finds == [1]


# ---------------------------------------------------------------------------
# Field layout against the C headers
# ---------------------------------------------------------------------------

STRUCTS = {
    # C typedef name -> (header, ctypes class name)
    "eni_channel_info_t": ("data_format.h", "_ChannelInfo"),
    "eni_data_header_t": ("data_format.h", "_DataHeader"),
    "eni_edf_annotation_t": ("edf.h", "_EdfAnnotation"),
    "eni_edf_file_t": ("edf.h", "_EdfFile"),
    "eni_xdf_stream_t": ("xdf.h", "_XdfStream"),
    "eni_xdf_file_t": ("xdf.h", "_XdfFile"),
}

C_SCALARS = {
    "char": ctypes.c_char,
    "int": ctypes.c_int,
    "int32_t": ctypes.c_int32,
    "int64_t": ctypes.c_int64,
    "double": ctypes.c_double,
    "bool": ctypes.c_bool,
}


def _strip_comments(text):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _header_text(name):
    return _strip_comments((INCLUDE / name).read_text(encoding="utf-8"))


def _defines():
    out = {}
    for name in ("data_format.h", "edf.h", "xdf.h"):
        for macro, value in re.findall(r"#define\s+(\w+)\s+(\d+)\b", _header_text(name)):
            out[macro] = int(value)
    return out


def _c_struct_fields(header, typedef):
    """[(name, base type, is_pointer, array length or None)] in declaration order."""
    text = _header_text(header)
    match = re.search(r"typedef\s+struct\s*\{([^{}]*)\}\s*" + typedef + r"\s*;", text)
    assert match, "%s not found in %s" % (typedef, header)
    defines = _defines()
    fields = []
    for decl in match.group(1).split(";"):
        decl = " ".join(decl.split())
        if not decl:
            continue
        m = re.fullmatch(r"(\w+)\s*(\*?)\s*(\w+)\s*(?:\[\s*(\w+)\s*\])?", decl)
        assert m, "cannot parse %r in %s" % (decl, typedef)
        base, star, name, dim = m.groups()
        length = None
        if dim is not None:
            length = int(dim) if dim.isdigit() else defines[dim]
        fields.append((name, base, bool(star), length))
    return fields


def _expected_ctype(base, is_pointer):
    if is_pointer:
        return ctypes.c_void_p  # only FILE * occurs
    if base in C_SCALARS:
        return C_SCALARS[base]
    if base.endswith("_t") and re.search(r"typedef\s+enum\b[^;]*\}\s*%s\s*;" % base,
                                         _header_text("data_format.h"), re.S):
        return ctypes.c_int  # an enum, passed as int
    if base in STRUCTS:
        return getattr(df, STRUCTS[base][1])
    raise AssertionError("no ctypes mapping for C type %r" % base)


@pytest.mark.parametrize("typedef", sorted(STRUCTS))
def test_struct_fields_match_the_c_header(typedef):
    header, cls_name = STRUCTS[typedef]
    cls = getattr(df, cls_name)
    c_fields = _c_struct_fields(header, typedef)
    py_fields = cls._fields_

    assert [f[0] for f in py_fields] == [f[0] for f in c_fields], typedef
    for (name, py_type), (_n, base, ptr, length) in zip(py_fields, c_fields):
        want = _expected_ctype(base, ptr)
        if length is None:
            assert py_type is want, "%s.%s: %r is not %r" % (typedef, name, py_type, want)
        else:
            assert issubclass(py_type, ctypes.Array), "%s.%s is not an array" % (typedef, name)
            assert py_type._type_ is want, "%s.%s element type" % (typedef, name)
            assert py_type._length_ == length, "%s.%s length" % (typedef, name)


def test_size_constants_match_the_c_headers():
    defines = _defines()
    assert df.ENI_DATA_MAX_CHANNELS == defines["ENI_DATA_MAX_CHANNELS"]
    assert df.ENI_DATA_MAX_LABEL == defines["ENI_DATA_MAX_LABEL"]
    assert df.ENI_EDF_MAX_ANNOTATIONS == defines["ENI_EDF_MAX_ANNOTATIONS"]
    assert df.ENI_XDF_MAX_STREAMS == defines["ENI_XDF_MAX_STREAMS"]


def _enum_values(text, typedef):
    body = re.search(r"typedef\s+enum\s*\{([^}]*)\}\s*%s\s*;" % typedef, text).group(1)
    values, nxt = {}, 0
    for entry in (e.strip() for e in body.split(",")):
        if not entry:
            continue
        name, _eq, value = (s.strip() for s in entry.partition("="))
        nxt = int(value, 0) if value else nxt
        values[name] = nxt
        nxt += 1
    return values


def test_overflow_status_matches_types_h():
    text = _strip_comments((INCLUDE / "types.h").read_text(encoding="utf-8"))
    assert df.ENI_ERR_OVERFLOW == _enum_values(text, "eni_status_t")["ENI_ERR_OVERFLOW"]


def test_format_enum_value_written_by_write_edf_is_edf():
    # write_edf() sets hdr.format = 1 for ENI_FORMAT_EDF
    values = _enum_values(_header_text("data_format.h"), "eni_data_format_t")
    assert values["ENI_FORMAT_EDF"] == 1


def test_documented_edf_file_size_on_64_bit():
    # edf.h: "the whole struct measures 332032 bytes (324 KB) on x86-64"
    if ctypes.sizeof(ctypes.c_void_p) != 8:
        pytest.skip("edf.h documents the size for 64-bit hosts")
    assert ctypes.sizeof(df._EdfFile) == 332032


def _c_compiler():
    for name in ("cc", "gcc", "clang"):
        path = shutil.which(name)
        if path:
            return path
    return None


def test_offsets_and_sizes_match_a_c_compiler(tmp_path):
    cc = _c_compiler()
    if cc is None:
        pytest.skip("no C compiler on PATH")
    if ctypes.sizeof(ctypes.c_void_p) != 8:
        pytest.skip("compares with a 64-bit C compiler")
    lines = []
    for typedef, (header, cls_name) in sorted(STRUCTS.items()):
        lines.append('printf("%s sizeof %%zu\\n", sizeof(%s));' % (typedef, typedef))
        for name, *_rest in _c_struct_fields(header, typedef):
            lines.append('printf("%s %s %%zu\\n", offsetof(%s, %s));'
                         % (typedef, name, typedef, name))
    source = tmp_path / "layout.c"
    source.write_text(
        "#include <stddef.h>\n#include <stdio.h>\n"
        '#include "eni/edf.h"\n#include "eni/xdf.h"\n'
        "int main(void) {\n" + "\n".join(lines) + "\nreturn 0;\n}\n",
        encoding="utf-8")
    exe = tmp_path / "layout.exe"
    build = subprocess.run(
        [cc, "-I", str(ROOT / "common" / "include"), "-I", str(ROOT / "platform" / "include"),
         str(source), "-o", str(exe)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    if build.returncode != 0:
        pytest.skip("C compiler could not build the probe: " + build.stdout[-300:])
    run = subprocess.run([str(exe)], stdout=subprocess.PIPE, universal_newlines=True)
    assert run.returncode == 0
    c_layout = {}
    for line in run.stdout.splitlines():
        typedef, name, value = line.split()
        c_layout[(typedef, name)] = int(value)
    # The probe must be a 64-bit build to compare with this interpreter
    assert c_layout[("eni_edf_file_t", "sizeof")] > c_layout[("eni_edf_file_t", "fp")] + 4

    for typedef, (_header, cls_name) in sorted(STRUCTS.items()):
        cls = getattr(df, cls_name)
        assert ctypes.sizeof(cls) == c_layout[(typedef, "sizeof")], typedef + " size"
        for name, _type in cls._fields_:
            assert getattr(cls, name).offset == c_layout[(typedef, name)], \
                "%s.%s offset" % (typedef, name)


# ---------------------------------------------------------------------------
# Error handling around the C calls (stand-in library)
# ---------------------------------------------------------------------------

class FakeLib:
    """Returns the status set for a function, 0 otherwise, and logs calls."""

    def __init__(self, **status):
        self.status = status
        self.calls = []
        self.headers = []

    def __getattr__(self, name):
        if name.startswith("__"):
            raise AttributeError(name)

        def call(*args):
            self.calls.append(name)
            if name == "eni_edf_create":
                self.headers.append(args[2]._obj)
            return self.status.get(name, 0)
        return call


@pytest.fixture
def fake(monkeypatch):
    def install(**status):
        lib = FakeLib(**status)
        monkeypatch.setattr(df, "_lib", lib)
        return lib
    return install


def test_read_edf_open_failure_raises_without_close(fake):
    lib = fake(eni_edf_open=4)
    with pytest.raises(OSError, match=r"eni_edf_open failed for 'a\.edf' \(status 4\)"):
        df.read_edf("a.edf")
    assert lib.calls == ["eni_edf_open"]


def test_read_edf_accepts_annotation_overflow(fake):
    lib = fake(eni_edf_read_annotations=df.ENI_ERR_OVERFLOW)
    out = df.read_edf("a.edf")
    assert out == {"header": out["header"], "records": [], "annotations": [],
                   "annotations_dropped": 0}
    assert lib.calls[-1] == "eni_edf_close"


@pytest.mark.parametrize("status", [2, 4, df.ENI_ERR_OVERFLOW + 1])
def test_read_edf_annotation_failure_raises_and_closes(fake, status):
    lib = fake(eni_edf_read_annotations=status)
    with pytest.raises(OSError, match=r"eni_edf_read_annotations failed .*status %d" % status):
        df.read_edf("a.edf")
    assert lib.calls[-1] == "eni_edf_close"


def test_write_edf_create_failure_raises(fake):
    lib = fake(eni_edf_create=2)
    with pytest.raises(OSError, match=r"eni_edf_create failed for 'o\.edf' \(status 2\)"):
        df.write_edf("o.edf", {"num_channels": 1, "channels": [{}]}, [[0.0]])
    assert "eni_edf_write_record" not in lib.calls


def test_write_edf_record_failure_raises_and_closes(fake):
    lib = fake(eni_edf_write_record=2)
    with pytest.raises(OSError, match=r"eni_edf_write_record failed \(status 2\)"):
        df.write_edf("o.edf", {"num_channels": 1, "channels": [{}]}, [[0.0], [1.0]])
    assert lib.calls.count("eni_edf_write_record") == 1
    assert "eni_edf_finalize" not in lib.calls
    assert lib.calls[-1] == "eni_edf_close"


def test_write_edf_annotation_and_finalize_failures(fake):
    lib = fake(eni_edf_write_annotation=2)
    with pytest.raises(OSError, match="eni_edf_write_annotation failed"):
        df.write_edf("o.edf", {"num_channels": 0}, [], annotations=[{"text": "x"}])
    assert lib.calls[-1] == "eni_edf_close"

    lib = fake(eni_edf_finalize=4)
    with pytest.raises(OSError, match=r"eni_edf_finalize failed \(status 4\)"):
        df.write_edf("o.edf", {"num_channels": 0}, [])
    assert lib.calls[-1] == "eni_edf_close"


def test_write_edf_header_defaults_and_truncation(fake):
    lib = fake()
    header = {
        "patient": "P" * 100,
        "start_date": "01.02.2026-extra",
        "num_channels": 2,
        "channels": [{"label": "L" * 100, "physical_dim": "microvolt"}, {}],
    }
    df.write_edf("o.edf", header, [[0.0, 0.0]] * 3)
    hdr = lib.headers[0]

    assert hdr.format == 1
    assert hdr.patient == b"P" * 79
    assert hdr.recording == b""
    assert hdr.start_date == b"01.02.2026-extr"
    assert hdr.num_channels == 2
    assert hdr.num_records == 3
    assert hdr.record_duration == 1.0
    assert hdr.channels[0].label == b"L" * (df.ENI_DATA_MAX_LABEL - 1)
    assert hdr.channels[0].physical_dim == b"microvo"
    ch = hdr.channels[1]
    assert (ch.label, ch.physical_dim) == (b"", b"uV")
    assert (ch.physical_min, ch.physical_max) == (-3200.0, 3200.0)
    assert (ch.digital_min, ch.digital_max) == (-32768, 32767)
    assert (ch.sample_rate, ch.samples_per_record) == (256.0, 256)
    assert lib.calls.count("eni_edf_write_record") == 3


def test_write_edf_ignores_channels_beyond_the_maximum(fake):
    lib = fake()
    channels = [{"label": "c%d" % i} for i in range(df.ENI_DATA_MAX_CHANNELS + 5)]
    df.write_edf("o.edf", {"num_channels": df.ENI_DATA_MAX_CHANNELS, "channels": channels}, [])
    hdr = lib.headers[0]
    last = df.ENI_DATA_MAX_CHANNELS - 1
    assert hdr.channels[last].label == ("c%d" % last).encode()


def test_read_xdf_open_failure_raises(fake):
    lib = fake(eni_xdf_open=3)
    with pytest.raises(OSError, match=r"eni_xdf_open failed for 'a\.xdf' \(status 3\)"):
        df.read_xdf("a.xdf")
    assert lib.calls == ["eni_xdf_open"]


def test_read_xdf_with_no_streams(fake):
    lib = fake()
    assert df.read_xdf("a.xdf") == {"streams": []}
    assert lib.calls == ["eni_xdf_open", "eni_xdf_close"]


# ---------------------------------------------------------------------------
# Round trips through a real shared library (skipped when none is built)
# ---------------------------------------------------------------------------

@pytest.fixture
def real_lib(monkeypatch):
    path = df._find_libeni()
    if path is None:
        pytest.skip("no shared libeni_common where _find_libeni() looks")
    try:
        lib = ctypes.CDLL(path)
        lib.eni_edf_open  # noqa: B018 - must export the data format API
        lib.eni_xdf_create
    except (OSError, AttributeError) as exc:
        pytest.skip("shared libeni_common unusable: %s" % exc)
    monkeypatch.setattr(df, "_lib", lib)
    return lib


def test_edf_round_trip(real_lib, tmp_path):
    path = str(tmp_path / "rt.edf")
    header = {
        "patient": "P1",
        "recording": "R1",
        "start_date": "30.12.26",
        "start_time": "10.20.30",
        "num_channels": 2,
        "record_duration": 1.0,
        "channels": [
            {"label": "Fp1", "physical_min": -100.0, "physical_max": 100.0,
             "sample_rate": 2.0, "samples_per_record": 2},
            {"label": "Fp2", "physical_dim": "mV", "physical_min": -100.0,
             "physical_max": 100.0, "sample_rate": 2.0, "samples_per_record": 2},
        ],
    }
    records = [[100.0, -100.0, 0.0, 50.0], [-50.0, 25.0, 100.0, -100.0]]

    df.write_edf(path, header, records)
    back = df.read_edf(path)

    h = back["header"]
    assert (h["patient"], h["recording"]) == ("P1", "R1")
    assert (h["start_date"], h["start_time"]) == ("30.12.26", "10.20.30")
    # num_records is left out: eni_edf_create() keeps the caller's count and
    # every write adds one, so the header says 4 here. Open PR #156 changes that.
    assert (h["num_channels"], h["record_duration"]) == (2, 1.0)
    assert [c["label"] for c in h["channels"]] == ["Fp1", "Fp2"]
    assert [c["physical_dim"] for c in h["channels"]] == ["uV", "mV"]
    assert [c["samples_per_record"] for c in h["channels"]] == [2, 2]
    assert len(back["records"]) == 2
    step = 200.0 / 65535  # one digital step of a 16-bit channel over +-100
    for got, want in zip(back["records"], records):
        assert got == pytest.approx(want, abs=step)
    assert back["annotations_dropped"] == 0


def test_edf_open_of_a_missing_file_raises(real_lib, tmp_path):
    with pytest.raises(OSError, match="eni_edf_open failed"):
        df.read_edf(str(tmp_path / "missing.edf"))


def test_xdf_read_of_a_file_written_by_the_library(real_lib, tmp_path):
    path = str(tmp_path / "rt.xdf").encode()
    xdf = df._XdfFile()
    assert real_lib.eni_xdf_create(ctypes.byref(xdf), path) == 0
    stream = df._XdfStream()
    stream.stream_id = 7
    stream.name = b"EEG-test"
    stream.type = b"EEG"
    stream.channel_count = 2
    stream.nominal_srate = 250.0
    stream.channel_format = b"double64"
    assert real_lib.eni_xdf_add_stream(ctypes.byref(xdf), ctypes.byref(stream)) == 0
    finalize = real_lib.eni_xdf_finalize(ctypes.byref(xdf))
    real_lib.eni_xdf_close(ctypes.byref(xdf))
    assert finalize == 0

    out = df.read_xdf(path.decode())

    assert len(out["streams"]) == 1
    s = out["streams"][0]
    assert (s["stream_id"], s["name"], s["type"]) == (7, "EEG-test", "EEG")
    assert (s["channel_count"], s["nominal_srate"]) == (2, 250.0)


def test_xdf_open_of_a_missing_file_raises(real_lib, tmp_path):
    with pytest.raises(OSError, match="eni_xdf_open failed"):
        df.read_xdf(str(tmp_path / "missing.xdf"))
