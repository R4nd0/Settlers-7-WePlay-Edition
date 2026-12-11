"""The lab's loopback mode for LAN participants: accepted addresses, unicast announcement, no network configuration touched."""
from pathlib import Path
import socket
import sys
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/installer'), str(ROOT / 'tools/lan_lab')]
import crossplay_lan as lan
import lobby_directory
import lan_loopback


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(('127.0.0.1', 0))
        return probe.getsockname()[1]


class Listing:
    def rows(self):
        return [dict(id='ab12cd34', title='Crossplay Lab', state='open', players=1, capacity=2, free_slots=1)]


class LoopbackModeTests(unittest.TestCase):
    def setUp(self):
        self.saved = (lobby_directory.private_address, lan.private_address, lan.Announcer._send)
        self.addCleanup(lambda: (setattr(lobby_directory, 'private_address', self.saved[0]),
                                 setattr(lan, 'private_address', self.saved[1]), setattr(lan.Announcer, '_send', self.saved[2])))

    def test_without_the_lab_switch_loopback_is_refused(self):
        with self.assertRaises(ValueError):
            lobby_directory.LanInterface('127.0.0.2', 24, 'x')

    def test_the_switch_accepts_loopback_hosts_only_and_keeps_the_other_checks(self):
        lan_loopback.enable()
        interface = lobby_directory.LanInterface('127.0.0.2', 24, 'LabLAN')
        self.assertEqual(str(interface.network), '127.0.0.0/24')
        for bad in ('127.0.0.0', '127.0.0.255', '8.8.8.8', '169.254.1.1', 'x'):
            with self.assertRaises(ValueError):
                lobby_directory.private_address(bad)
        self.assertEqual(lobby_directory.private_address('192.168.1.5'), '192.168.1.5')
        room = lan.LanRoom('a' * 32, '127.0.0.0/24', '127.0.0.2')
        overlay = lan.LanOverlay(interface, host=True, room=room, enumerate_=lambda: [interface])
        self.assertTrue(overlay.alive())

    def test_unicast_announcements_reach_each_participants_own_listener(self):
        lan_loopback.enable()
        ports = [free_udp_port(), free_udp_port()]
        listeners = [lan.Listener(port=port, own=lambda: frozenset({'127.0.0.3'})).start() for port in ports]
        self.addCleanup(lambda: [item.close() for item in listeners])
        interface = lobby_directory.LanInterface('127.0.0.2', 24, 'LabLAN')
        overlay = lan.LanOverlay(interface, host=True, enumerate_=lambda: [interface])
        lan.Announcer._send = lan_loopback.unicast_sender(ports)
        announcer = lan.Announcer(overlay, Listing(), 'a' * 64, 'rc4.18-dev.7', interval=.05).start()
        self.addCleanup(announcer.close)
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline and not all(item.rows() for item in listeners):
            time.sleep(.05)
        for item in listeners:
            rows = item.rows()
            self.assertEqual(len(rows), 1)
            self.assertEqual(item.host_of(rows[0]['id']), '127.0.0.2')

    def test_a_participant_does_not_list_its_own_announcement(self):
        lan_loopback.enable()
        port = free_udp_port()
        listener = lan.Listener(port=port, own=lambda: frozenset({'127.0.0.2'})).start()
        self.addCleanup(listener.close)
        interface = lobby_directory.LanInterface('127.0.0.2', 24, 'LabLAN')
        overlay = lan.LanOverlay(interface, host=True, enumerate_=lambda: [interface])
        lan.Announcer._send = lan_loopback.unicast_sender([port])
        announcer = lan.Announcer(overlay, Listing(), 'a' * 64, 'rc4.18-dev.7', interval=.05).start()
        self.addCleanup(announcer.close)
        time.sleep(.6)
        self.assertEqual(listener.rows(), [])


class ProductPathsStayPrivateTests(unittest.TestCase):
    def test_no_product_file_knows_the_lab_switch(self):
        for folder in ('tools/installer', 'tools/desktop', 'tools/gold', 'tools/game-directory'):
            for path in (ROOT / folder).rglob('*'):
                if path.suffix in ('.py', '.cs', '.lua') and path.is_file():
                    text = path.read_text(encoding='utf-8', errors='replace')
                    self.assertNotIn('lan_loopback', text, str(path))
                    self.assertNotIn('--loopback', text, str(path))

    def test_product_modules_refuse_loopback_and_public_addresses_in_a_fresh_process(self):
        import subprocess
        code = (
            "import sys;sys.path.insert(0,r'%s')\n"
            "import lobby_directory as d, crossplay_lan as l\n"
            "for value in ('127.0.0.2','8.8.8.8','169.254.1.1'):\n"
            "    for call in (lambda: d.private_address(value), lambda: d.LanInterface(value,24,'x'),\n"
            "                 lambda: l.LanRoom('a'*32,'127.0.0.0/24',value)):\n"
            "        try: call()\n"
            "        except ValueError: continue\n"
            "        raise SystemExit('accepted '+value)\n"
            "assert d.private_address('192.168.1.5')=='192.168.1.5'\n"
        ) % (ROOT / 'tools/installer')
        result = subprocess.run([sys.executable, '-I', '-B', '-c', code], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)


if __name__ == '__main__':
    unittest.main()
