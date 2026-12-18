"""ENIProvider must never call into a native library it cannot bind correctly.

poll() used to load any libeni_common it could find and call
eni_provider_poll(float*, uint32*, uint64*). The C function is
eni_provider_poll(eni_provider_t *prov, eni_event_t *ev), so with a real
library present the zeroed float buffer was read as a provider struct whose
`running` flag is 0: the call always returned ENI_ERR_RUNTIME and poll() fell
back to synthetic data. Calling C with the wrong signature is never safe, and
the path could not return real samples, so it was removed.
"""

import os
import sys
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))


class TestProviderDoesNotCallNative(unittest.TestCase):
    def test_poll_never_loads_or_calls_a_native_library(self):
        import eni.core as core

        # Simulate an installed libeni_common: before the fix, ENIProvider
        # found it, loaded it with ctypes.CDLL and called eni_provider_poll.
        with mock.patch.object(core, "_find_library", create=True,
                               return_value="/opt/fake/libeni_common.so"), \
             mock.patch("ctypes.CDLL") as cdll:
            with core.ENIProvider("simulator") as provider:
                packet = provider.poll()

        cdll.assert_not_called()
        self.assertEqual(packet["num_channels"], 64)
        self.assertEqual(len(packet["samples"]), 64)
        self.assertTrue(all(isinstance(s, float) for s in packet["samples"]))

    def test_poll_requires_connect(self):
        from eni.core import ENIError, ENIProvider

        with self.assertRaises(ENIError):
            ENIProvider("simulator").poll()


if __name__ == "__main__":
    unittest.main()
