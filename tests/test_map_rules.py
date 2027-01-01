"""The host's Map Forge variant reaches every guest of a room (tools/installer/map_rules.py)."""
import hashlib
from pathlib import Path
import sys
import tempfile
import time
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/gold'), str(ROOT / 'tools/installer'), str(ROOT / 'tests')]
import crossplay_content  # noqa: E402
import crossplay_late_join as late  # noqa: E402
import crossplay_lobby as lobby  # noqa: E402
import ingame_directory  # noqa: E402
import map_rules  # noqa: E402
from test_crossplay_late_join import LateJoinTests, Steps  # noqa: E402
from test_crossplay_late_join import until as eventually  # noqa: E402
from test_crossplay_lobby import CONTENT, FakeCatalog, Fixture, overlay, until  # noqa: E402

MAP = 'Maps\\Skirmish\\s02_m05_Twin_Peaks'
DATA = b'BAF' + bytes(range(256)) * 80  # three messages


def write(profile, name, data):
    folder = profile / 'MapForge/Maps/Skirmish/s02_m05_Twin_Peaks'
    folder.mkdir(parents=True, exist_ok=True)
    (folder / (name + '.s7s')).write_bytes(data)
    return folder


class FileTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.profile = Path(folder.name).resolve()

    def test_a_stored_variant_is_the_hosts_file_and_never_replaces_the_players_own(self):
        self.assertEqual(map_rules.store(self.profile, MAP, 'Elf Punkte', DATA), 'Elf Punkte')
        self.assertEqual(map_rules.store(self.profile, MAP, 'Elf Punkte', DATA), 'Elf Punkte')  # the same file again
        self.assertEqual(map_rules.load(self.profile, MAP, 'Elf Punkte'), DATA)
        other = b'BAF another'
        for _ in range(2):
            self.assertEqual(map_rules.store(self.profile, MAP, 'Elf Punkte', other), 'Elf Punkte (2)')
        self.assertEqual(map_rules.load(self.profile, MAP, 'Elf Punkte'), DATA)
        folder = self.profile / 'MapForge/Maps/Skirmish/s02_m05_Twin_Peaks'
        self.assertEqual(sorted(p.name for p in folder.iterdir()), ['Elf Punkte (2).s7s', 'Elf Punkte.s7s'])

    def test_a_name_or_map_from_the_network_cannot_leave_the_folder(self):
        for name in ('', '..', '../x', 'a/b', 'a\\b', 'C:x', 'x ', ' x', '.x', 'x.', 'nul', 'COM1.s7s', 'a\nb', 'x' * 65, 7, None):
            with self.subTest(name=name), self.assertRaises(map_rules.RulesError):
                map_rules.store(self.profile, MAP, name, DATA)
        for path in ('..\\x', 'Maps\\..\\..\\x', 'C:\\x', ''):
            with self.subTest(path=path), self.assertRaises(map_rules.RulesError):
                map_rules.store(self.profile, path, 'x', DATA)
        self.assertEqual(list(self.profile.iterdir()), [])
        for data in (b'', b'BAF', b'MZ' + DATA, b'BAF' + bytes(map_rules.MAX_BYTES)):
            with self.assertRaises(map_rules.RulesError):
                map_rules.store(self.profile, MAP, 'x', data)

    def test_the_name_from_the_game_is_utf8_or_its_ansi_page(self):
        for raw in ('Fünf'.encode('utf-8'), 'Fünf'.encode('cp1252')):
            self.assertEqual(map_rules.decode_name(raw.hex()), 'Fünf')
        for bad in ('', 'zz', '2e2e', b'x'.hex() + '00'):
            with self.assertRaises(map_rules.RulesError):
                map_rules.decode_name(bad)

    def test_parts_count_only_complete_in_order_and_with_the_announced_digest(self):
        digest, parts = map_rules.messages('Elf', DATA)
        self.assertEqual((digest, len(parts)), (hashlib.sha256(DATA).hexdigest(), 3))

        def take(sequence, wanted=digest):
            receiver = map_rules.Receiver()
            for part in sequence:
                receiver.add(part)
            return receiver.take(wanted)
        self.assertEqual(take(parts), ('Elf', DATA))
        self.assertEqual(take(parts[:2] + parts), ('Elf', DATA))  # a new beginning counts
        for wrong in ([], parts[:2], parts[1:], [parts[0], parts[2], parts[1]], parts + parts[2:],
                      [dict(parts[0], name='../x')] + parts[1:], [dict(parts[0], data='%')] + parts[1:], [{'t': 'rules'}]):
            with self.assertRaises(map_rules.RulesError):
                take(wrong)
        with self.assertRaises(map_rules.RulesError):
            take(parts, '0' * 64)

    def test_the_snapshot_names_the_variant_for_the_game(self):
        raw = ingame_directory.snapshot('c' * 32, 1, [], set(), status=('binding', '', 'e', 0), rules='Fünf')
        self.assertTrue(raw.endswith(b'|0\n#v|46c3bc6e66\n'), raw)
        self.assertNotIn(b'#v|', ingame_directory.snapshot('c' * 32, 1, [], set(), status=('binding', '', 'e', 0)))


class RoomTests(Fixture):
    def setUp(self):
        super().setUp()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        for name, profile in (('host', 'THE SETTLERS 7 - History Edition'), ('guest', 'Profiles')):
            (self.root / name / 'LocalData/ProfileRoot' / profile).mkdir(parents=True)
        self.stack.enter_context(patch.object(crossplay_content, 'Catalog', FakeCatalog))
        self.stack.enter_context(patch.object(lobby, '_local_services', lambda resources, root, edition, *a, **k: (
            Mock(pump=Mock(return_value=None)), dict(gold_auth_port=40001, gold_config_port=40002) if edition == 1 else {})))
        self.stack.enter_context(patch('platform_standalone.load', return_value=None))
        # The product keeps its folders short for the game; the temporary folder of a test is longer.
        self.stack.enter_context(patch('crossplay_session.profile_directory',
            lambda root, edition: root / 'LocalData/ProfileRoot' / ('Profiles' if edition == 1 else 'THE SETTLERS 7 - History Edition')))

    def host(self):
        host = lobby.LobbyHost(self.root / 'host', FakeCatalog(), edition=3, name='SteamHost',
                               map_path=lobby.HOST_CHOICE_MAP, overlay=overlay(True), seats=4)
        self.addCleanup(host.close)
        return host

    def guest(self, host):
        guest = lobby.LobbyGuest(self.root / 'guest', FakeCatalog(), edition=1, name='GoldGuest', overlay=overlay(False),
                                 control_token=host.control_token, content=CONTENT)
        self.addCleanup(guest.close)
        seen = []
        return guest, until(lambda: next((e for e in seen if e['t'] in ('start', 'refused')), None),
                            host.pump, lambda: seen.extend(guest.pump()))

    def test_the_guest_has_the_hosts_file_before_its_game_gets_the_room(self):
        host = self.host()
        write(self.root / 'host/LocalData/ProfileRoot/THE SETTLERS 7 - History Edition', 'Elf', DATA)
        self.assertTrue(host.set_rules(b'Elf'.hex(), MAP))
        self.assertTrue(host.choose_map(MAP, 4))
        self.assertFalse(host.set_rules(b'Elf'.hex(), MAP))  # the room has its map: nothing changes any more
        guest, start = self.guest(host)
        guest.prepare(start['values'])
        self.assertEqual(guest.rules_name, 'Elf')
        self.assertEqual(map_rules.load(self.root / 'guest/LocalData/ProfileRoot/Profiles', MAP, 'Elf'), DATA)

    def test_a_room_with_the_standard_rules_says_nothing_about_them(self):
        host = self.host()
        host.choose_map(MAP, 4)
        guest, start = self.guest(host)
        self.assertIsNone(start['values']['rules'])
        guest.prepare(start['values'])
        self.assertEqual(guest.rules_name, '')
        self.assertFalse((self.root / 'guest/LocalData/ProfileRoot/Profiles/MapForge').exists())

    def test_a_missing_file_or_a_start_without_its_parts_never_plays_other_rules(self):
        host = self.host()
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_rules_unreadable'):
            host.set_rules(b'Elf'.hex(), MAP)
        host.choose_map(MAP, 4)
        guest, start = self.guest(host)
        with self.assertRaisesRegex(lobby.LobbyError, 'crossplay_rules_invalid'):
            guest.prepare(dict(start['values'], rules='0' * 64))


class LateJoinRulesTests(LateJoinTests):
    """Only the two cases below; the inherited ones run in their own file."""
    def test_the_hosts_variant_goes_to_the_service_before_the_map(self):
        for failure in (None, lobby.LobbyError('crossplay_rules_unreadable')):
            with self.subTest(failure=failure):
                steps, calls = Steps(), []
                steps.service.listable = False

                def set_rules(*values):
                    calls.append(('rules', *values))
                    if failure:
                        raise failure
                    return True
                steps.service.set_rules = set_rules
                steps.service.choose_map = lambda *values: calls.append(('map', *values)) or True
                backend, game, bridge, join = self.run_join(steps, late.CREATE_ID)
                eventually(lambda: self.bound(backend))
                bridge.locks.append((late.RULES_ANNOUNCE + '456c66:' + MAP, 4))
                eventually(lambda: calls)
                bridge.locks.append((late.MAP_ANNOUNCE + MAP, 4))
                if failure:
                    time.sleep(.6)
                    self.assertEqual((calls, steps.published), ([('rules', '456c66', MAP)], []))
                else:
                    eventually(lambda: steps.published)
                    self.assertEqual(calls, [('rules', '456c66', MAP), ('map', MAP, 4)])
                join.close()

    def test_a_guests_game_hears_the_variant_before_the_room_and_it_is_gone_afterwards(self):
        steps, told = Steps(), []
        steps.service.rules_name = 'Elf'
        hand_over = steps.hand_over
        steps.hand_over = lambda binding: told.append('room') or hand_over(binding)
        with patch('test_crossplay_late_join.Bridge.set_rules', lambda bridge, name: told.append(name), create=True):
            backend, game, bridge, join = self.run_join(steps, 'a' * 32)
            eventually(lambda: self.bound(backend))
            self.assertEqual(told, ['Elf', 'room'])
            bridge.requests.append(late.LEFT_ID)
            eventually(lambda: told[-1] == '')
            join.close()


for _name in dir(LateJoinTests):
    if _name.startswith('test_') and _name not in LateJoinRulesTests.__dict__:
        setattr(LateJoinRulesTests, _name, None)
del LateJoinTests

if __name__ == '__main__':
    unittest.main()
