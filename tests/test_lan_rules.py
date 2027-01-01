"""\"Play on LAN\": every launcher of the group gets the Map Forge variants of the others (tools/installer/lan_rules.py)."""
import os
from pathlib import Path
import socket
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/gold'), str(ROOT / 'tools/installer')]
import lan_rules  # noqa: E402

MAP = 'Maps\\Skirmish\\s02_m05_Twin_Peaks'


class LanRulesTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        with socket.socket() as probe:
            probe.bind(('127.0.0.1', 0))
            self.port = probe.getsockname()[1]

    def profile(self, name):
        path = self.root / name
        path.mkdir(exist_ok=True)
        return path

    def write(self, profile, name, data, seconds, where=MAP):
        folder = profile / 'MapForge' / where.replace('\\', '/')
        folder.mkdir(parents=True, exist_ok=True)
        (folder / (name + '.s7s')).write_bytes(data)
        os.utime(folder / (name + '.s7s'), (seconds, seconds))

    def content(self, profile):
        return {key: value[2].read_bytes() for key, value in lan_rules.scan(profile).items()}

    def share(self, *profiles, strangers=()):
        addresses = [f'127.0.0.{number}' for number in range(2, 2 + len(profiles))]
        result = []
        for profile, address in zip(profiles, addresses):
            peers = tuple(a for a in addresses if a != address and a not in strangers) if address not in strangers else tuple(addresses)
            item = lan_rules.LanRules(profile, address, lambda peers=peers: peers, port=self.port, poll=.05).start()
            self.addCleanup(item.close)
            result.append(item)
        return result

    def until(self, condition):
        deadline = time.monotonic() + 8
        while not condition():
            if time.monotonic() > deadline:
                raise AssertionError('bounded test deadline exceeded')
            time.sleep(.02)

    def test_every_pc_of_three_gets_every_variant_also_one_made_during_the_game(self):
        a, b, c = (self.profile(name) for name in 'abc')
        self.write(a, 'Elf', b'BAF eleven', 1000)
        self.write(b, 'Mehr Berge', b'BAF' + bytes(100000), 2000, 'WIPMaps\\Skirmish\\WP_Two_Mesas (FFA)')
        self.share(a, b, c)
        self.until(lambda: self.content(a) == self.content(b) == self.content(c) and len(self.content(a)) == 2)
        self.write(c, 'Spät', b'BAF late', 3000)
        self.until(lambda: self.content(a) == self.content(b) == self.content(c) and len(self.content(a)) == 3)

    def test_two_files_of_one_name_agree_on_the_newer_one_and_lose_nothing(self):
        a, b = self.profile('a'), self.profile('b')
        self.write(a, 'Elf', b'BAF old', 1000)
        self.write(b, 'Elf', b'BAF new', 2000)
        self.share(a, b)
        both = {(MAP, 'Elf'): b'BAF new', (MAP, 'Elf (2)'): b'BAF old'}
        self.until(lambda: self.content(a) == self.content(b) == both)
        time.sleep(.3)
        self.assertEqual((self.content(a), self.content(b)), (both, both))  # and it stays like that

    def test_a_pc_that_is_no_member_of_the_group_gets_nothing(self):
        a, b = self.profile('a'), self.profile('b')
        self.write(a, 'Elf', b'BAF eleven', 1000)
        self.share(a, b, strangers=('127.0.0.3',))
        time.sleep(.6)
        self.assertEqual(self.content(b), {})

    def test_what_another_pc_says_cannot_leave_the_folder_or_bring_other_files(self):
        a = self.profile('a')
        item = lan_rules.LanRules(a, '127.0.0.2', tuple, port=self.port)
        import hashlib
        import json
        for where, name, data in (('..\\x', 'Elf', b'BAF x'), (MAP, '../x', b'BAF x'), (MAP, 'nul', b'BAF x'), (MAP, 'Elf', b'MZ x')):
            row = [where, name, 5, hashlib.sha256(data).hexdigest()]
            item.ask = lambda peer, request, limit, row=row, data=data: json.dumps([row]).encode() if request == b'list\n' else data
            with self.subTest(where=where, name=name):
                try:
                    item.fetch('127.0.0.3')
                except ValueError:
                    pass
                self.assertEqual(lan_rules.scan(a), {})
        self.assertEqual([p for p in self.root.rglob('*') if p.is_file()], [])


if __name__ == '__main__':
    unittest.main()
