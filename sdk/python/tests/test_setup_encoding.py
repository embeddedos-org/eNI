"""setup.py must read README.md as UTF-8 whatever the system encoding is.

README.md contains non-ASCII characters. Without an explicit encoding,
open() uses the locale's, and `pip install` of the SDK then fails with
UnicodeDecodeError, for example under LC_ALL=C with UTF-8 mode off or on a
Windows system with a Japanese or Chinese code page.
"""
import os
import subprocess
import sys
import tempfile
import unittest

_SDK = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Stands in for setuptools, so the test neither needs nor runs a build.
_FAKE_SETUPTOOLS = """
def find_packages():
    return ["eni"]

def setup(**kwargs):
    assert kwargs["long_description"].startswith("# eNI")
"""


class TestSetupEncoding(unittest.TestCase):
    def test_readme_is_read_as_utf8_in_the_c_locale(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "setuptools.py"), "w") as f:
                f.write(_FAKE_SETUPTOOLS)
            env = dict(os.environ, PYTHONPATH=d, LC_ALL="C",
                       PYTHONUTF8="0", PYTHONCOERCECLOCALE="0")
            result = subprocess.run([sys.executable, "setup.py"], cwd=_SDK, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.assertEqual(result.returncode, 0,
                         result.stderr.decode("ascii", "replace"))


if __name__ == "__main__":
    unittest.main()
