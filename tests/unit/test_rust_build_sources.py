# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project

"""The C files that bindings/rust/build.rs compiles must link on their own.

Builds the same list of files with the C compiler and links a program that
uses every function bindings/rust/src/lib.rs declares, so a missing file shows
up without a Rust toolchain.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
RUST = os.path.join(ROOT, "bindings", "rust")
CC = shutil.which("cc")
TARGET_OS = {"darwin": "macos", "linux": "linux"}.get(sys.platform)


def _read(*parts):
    with open(os.path.join(*parts), encoding="utf-8") as f:
        return f.read()


def _build_sources():
    """Repository paths of the files build.rs compiles for this system."""
    text = _read(RUST, "build.rs")
    files = ["common/src/" + n
             for n in re.findall(r'\.file\(format!\("\{\}/(\w+\.c)", common_src\)\)', text)]
    adapter = re.search(r'Ok\("%s"\) => format!\("\{\}/([\w/]+\.c)"' % TARGET_OS, text)
    if adapter and ".file(&platform_src)" in text:
        files.append(adapter.group(1))
    return files


@unittest.skipUnless(CC and TARGET_OS, "needs a C compiler on Linux or macOS")
class TestRustBuildSources(unittest.TestCase):
    def test_every_declared_function_links(self):
        block = re.search(r'extern "C" \{(.*?)\n\}', _read(RUST, "src", "lib.rs"), re.S)
        names = re.findall(r"pub fn (\w+)\(", block.group(1))
        self.assertIn("eni_session_init", names)

        with tempfile.TemporaryDirectory() as tmp:
            main_c = os.path.join(tmp, "main.c")
            with open(main_c, "w", encoding="utf-8") as f:
                f.write('#include "eni/config.h"\n#include "eni/dsp.h"\n'
                        '#include "eni/event.h"\n#include "eni/session.h"\n'
                        "typedef void (*fn)(void);\nfn volatile used[] = {\n")
                f.writelines("    (fn)%s,\n" % name for name in names)
                f.write("};\nint main(void) { return used[0] == 0; }\n")
            result = subprocess.run(
                [CC, "-w", "-I", os.path.join(ROOT, "common", "include"),
                 "-I", os.path.join(ROOT, "platform", "include"), main_c]
                + [os.path.join(ROOT, f) for f in _build_sources()]
                + ["-o", os.path.join(tmp, "main"), "-lm", "-lpthread"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        self.assertEqual(result.returncode, 0, result.stdout)


if __name__ == "__main__":
    unittest.main()
