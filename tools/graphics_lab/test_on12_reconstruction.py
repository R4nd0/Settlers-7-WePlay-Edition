"""Parent connection ABI and ownership ACK tests; no processes or GPU start."""
import json
import os
from pathlib import Path
import struct
import unittest
from unittest.mock import Mock, patch

from . import on12_reconstruction as sdk


class Configuration(unittest.TestCase):
    def setUp(self):
        self.source = dict(pid=100, creation=12345, parent=os.getpid())
        self.worker = dict(pid=200, creation=23456, parent=os.getpid())
        self.arguments = dict(encoding=2, units_to_meters=.01)

    def packet(self, **changed):
        return sdk.configuration(self.source, self.worker, (12, 16), '0123456789abcdef0123456789abcdef', (1280, 720), (1920, 1080), **{**self.arguments, **changed})

    def test_cross_architecture_layout_and_nonce(self):
        packet = self.packet()
        self.assertEqual(len(packet), 120)
        self.assertEqual(struct.unpack_from('<4I', packet), (120, 1, 1, 1))
        values = sdk.CONNECTION.unpack_from(packet, 16)
        self.assertEqual(values[:8], (104, 1, 100, 200, 12345, 23456, 12, 16))
        self.assertEqual(values[8:12], (0x01234567, 0x89abcdef, 0x01234567, 0x89abcdef))
        self.assertEqual(values[12:20], (1280, 720, 1920, 1080, 0, 2, 4, 0))
        self.assertAlmostEqual(values[20], .01)

    def test_unknown_encoding_units_or_provider_rejected(self):
        for values in (dict(encoding=0), dict(encoding=True), dict(units_to_meters=0), dict(units_to_meters=float('nan')), dict(units_to_meters=True), dict(mode='unknown'), dict(depth_flags=4), dict(sequence=0)):
            with self.subTest(values=values), self.assertRaises(ValueError): self.packet(**values)

    def test_foreign_parent_and_reused_identity_rejected(self):
        self.worker['parent'] += 1
        with self.assertRaises(ValueError): self.packet()
        self.worker['parent'] = os.getpid(); self.worker['pid'] = self.source['pid']
        with self.assertRaises(ValueError): self.packet()
        self.worker['pid'] = 200; self.source['creation'] = 0
        with self.assertRaises(ValueError): self.packet()

    def test_invalid_handles_and_extents_rejected(self):
        for handles in ((0, 4), (12, 12), (13, 16), (0x100000000, 16)):
            with self.assertRaises(ValueError): sdk.configuration(self.source, self.worker, handles, '1'*32, (1280,720), (1920,1080), **self.arguments)
        with self.assertRaises(ValueError): sdk.configuration(self.source, self.worker, (12,16), '1'*32, (1280,720), (1920,1200), **self.arguments)


class Acknowledgement(unittest.TestCase):
    def session(self):
        session = object.__new__(sdk.Session)
        session.failed = session.acknowledged = False; session.started = True; session.started_at = 100
        session.case = Path('unused'); session.remote = [12, 16]; session.report = dict(errors=[])
        session.publish = Mock(); session.close_unconsumed = Mock()
        return session

    def observe(self, session, state, now=101):
        with patch.object(sdk.recover, '_read', return_value=(json.dumps(state).encode(), None)), patch.object(sdk.time, 'monotonic', return_value=now):
            session.observe(Mock())

    def state(self, consumed=True):
        return dict(reconstruction_sequence=1, reconstruction_config_complete=True, reconstruction_pipes_consumed=consumed, reconstruction_hr=0, reconstruction_ready=True)

    def test_consumed_endpoints_are_never_closed_by_parent(self):
        session = self.session(); self.observe(session, self.state())
        self.assertTrue(session.acknowledged); self.assertEqual(session.remote, [])
        session.close_unconsumed.assert_not_called()

    def test_rejected_unconsumed_endpoints_close_only_after_terminal_ack(self):
        session = self.session(); state = self.state(False); state['reconstruction_hr'] = -1
        self.observe(session, state)
        session.close_unconsumed.assert_called_once(); self.assertTrue(session.failed)

    def test_incomplete_ack_retains_uncertain_endpoints(self):
        session = self.session(); state = self.state(False); state['reconstruction_config_complete'] = False
        self.observe(session, state)
        session.close_unconsumed.assert_not_called(); self.assertFalse(session.acknowledged)
        self.assertEqual(session.remote, [12,16])

    def test_timeout_retains_uncertain_endpoints_without_restarting(self):
        session = self.session(); session.start = Mock(); self.observe(session, {}, now=131)
        self.assertTrue(session.failed); self.assertEqual(session.remote, [12,16])
        session.close_unconsumed.assert_not_called(); session.start.assert_not_called()
        self.observe(session, self.state(False), now=132)
        session.close_unconsumed.assert_not_called()

    def test_missing_ownership_ack_is_failure(self):
        session = self.session(); state = self.state(); del state['reconstruction_pipes_consumed']
        self.observe(session, state)
        self.assertTrue(session.failed); self.assertEqual(session.remote, [12,16]); session.close_unconsumed.assert_not_called()

    def test_explicit_later_disable_updates_runtime_state(self):
        session = self.session(); self.observe(session, self.state())
        state = self.state(False); state.update(reconstruction_sequence=2,reconstruction_ready=False,reconstruction_applied=962)
        self.observe(session, state)
        self.assertFalse(session.failed); self.assertFalse(session.report['ready']); self.assertEqual(session.report['applied'],962)
        session.close_unconsumed.assert_not_called()

    def test_replacement_before_ack_never_closes_uncertain_values(self):
        session = self.session(); state = self.state(False); state['reconstruction_sequence']=2
        self.observe(session,state)
        self.assertTrue(session.failed); self.assertEqual(session.remote,[12,16]); session.close_unconsumed.assert_not_called()

    def test_report_write_failure_never_escapes_into_game(self):
        session=self.session()
        with patch.object(sdk.recover,'_atomic',side_effect=PermissionError('diagnostic output unavailable')):
            self.assertFalse(sdk.Session.publish(session))
        self.assertEqual(session.report['report_io_failed'],'PermissionError')


if __name__ == '__main__': unittest.main()
