"""run_all_tests.py must use its own interpreter and find the tests anywhere."""
import os
import sys
import unittest
from unittest import mock

import run_all_tests

_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


class TestRunAllTests(unittest.TestCase):
    def test_runs_pytest_of_this_interpreter_from_the_repository_root(self):
        with mock.patch("subprocess.run") as run, self.assertRaises(SystemExit) as cm:
            run.return_value.returncode = 3
            run_all_tests.main()
        command = run.call_args.args[0]
        self.assertEqual(command[:3], [sys.executable, "-m", "pytest"])
        self.assertTrue(os.path.samefile(run.call_args.kwargs["cwd"], _ROOT))
        self.assertEqual(cm.exception.code, 3)


if __name__ == "__main__":
    unittest.main()
