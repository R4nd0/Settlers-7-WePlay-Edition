import http.client
import ssl
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/installer'))
import windows_system  # noqa: E402


class TrustedConnectionTests(unittest.TestCase):
    # Sandbox 2026-12-05: a fresh Windows had no root for the directory origin
    # yet, so the first Python request failed with CERTIFICATE_VERIFY_FAILED.

    def connection(self):
        return windows_system.TrustedHTTPSConnection('directory.invalid', timeout=4)

    def test_missing_root_is_primed_once_then_verified_again(self):
        with mock.patch.object(http.client.HTTPSConnection, 'connect',
                               side_effect=[ssl.SSLCertVerificationError('unknown root'), None]) as connect, \
                mock.patch.object(windows_system, 'prime_windows_root') as prime, \
                mock.patch.object(windows_system.os, 'name', 'nt'):
            connection = self.connection()
            before = connection._context
            connection.connect()
        prime.assert_called_once_with('directory.invalid', 443, timeout=4)
        self.assertEqual(connect.call_count, 2)
        self.assertIsNot(connection._context, before)
        self.assertEqual(connection._context.verify_mode, ssl.CERT_REQUIRED)
        self.assertTrue(connection._context.check_hostname)

    def test_a_second_verification_failure_is_not_hidden(self):
        failure = ssl.SSLCertVerificationError('still untrusted')
        with mock.patch.object(http.client.HTTPSConnection, 'connect', side_effect=[failure, failure]) as connect, \
                mock.patch.object(windows_system, 'prime_windows_root', side_effect=OSError('offline')), \
                mock.patch.object(windows_system.os, 'name', 'nt'):
            with self.assertRaises(ssl.SSLCertVerificationError):
                self.connection().connect()
        self.assertEqual(connect.call_count, 2)

    def test_other_platforms_and_other_errors_are_not_retried(self):
        with mock.patch.object(http.client.HTTPSConnection, 'connect',
                               side_effect=ssl.SSLCertVerificationError('x')) as connect, \
                mock.patch.object(windows_system, 'prime_windows_root') as prime, \
                mock.patch.object(windows_system.os, 'name', 'posix'):
            with self.assertRaises(ssl.SSLCertVerificationError):
                self.connection().connect()
        prime.assert_not_called()
        self.assertEqual(connect.call_count, 1)
        with mock.patch.object(http.client.HTTPSConnection, 'connect', side_effect=TimeoutError()) as connect, \
                mock.patch.object(windows_system, 'prime_windows_root') as prime, \
                mock.patch.object(windows_system.os, 'name', 'nt'):
            with self.assertRaises(TimeoutError):
                self.connection().connect()
        prime.assert_not_called()

    def test_https_clients_use_the_trusted_connection(self):
        import discord_directory, game_directory, public_directory, update_client
        for module in (discord_directory, game_directory, public_directory, update_client):
            self.assertIs(module.HTTPS_CONNECTION, windows_system.TrustedHTTPSConnection, module.__name__)


if __name__ == '__main__':
    unittest.main()
