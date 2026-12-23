import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from contextlib import nullcontext
import tomllib
import unittest
from unittest.mock import MagicMock, Mock, patch

sys.path[:0] = [str(Path(__file__).resolve().parents[1] / 'tools/installer')]
import easytier_runtime as runtime
from internet_room import Room, InternetError, PUBLIC_BOOTSTRAP
from lobby_directory import LanInterface

ROOM = Room('a' * 32, 'b' * 64, '10.203.77.0/24')


def row(ip, cost='p2p', name='Guest'):
    return dict(ipv4=ip, cidr=ip + '/24', cost=cost, hostname=name)


class RuntimeTests(unittest.TestCase):
    def test_crossplay_tcp_is_opt_in_and_only_targets_coordinator(self):
        for address in (ROOM.coordinator,'10.203.77.2'):
            ordinary=tomllib.loads(runtime.configuration(ROOM,address,'id','WePlay-id'))
            candidate=tomllib.loads(runtime.configuration(ROOM,address,'id','WePlay-id',crossplay=True))
            self.assertNotIn('9113',json.dumps(ordinary))
            self.assertEqual(candidate['flags'],ordinary['flags'])
            self.assertTrue(candidate['flags']['enable_encryption'])
            self.assertEqual(candidate['flags']['encryption_algorithm'],'aes-gcm')
            chains=candidate['acl']['acl_v1']['chains']
            inbound=next(c for c in chains if c['chain_type']==1)
            rules=[r for r in inbound.get('rules',[]) if r['protocol']==1]
            self.assertEqual(bool(rules),address==ROOM.coordinator)
            for rule in rules:
                self.assertEqual(set(rule['ports']),{'9113'})
                self.assertEqual(rule['destination_ips'],[ROOM.coordinator+'/32'])
            outbound=next(c for c in chains if c['chain_type']==2)
            requests=[r for r in outbound['rules'] if r['protocol']==1 and 'ports' in r]
            self.assertEqual(len(requests),1)
            self.assertEqual(requests[0]['destination_ips'],[ROOM.coordinator+'/32'])
            self.assertEqual(set(requests[0]['ports']),{'9113'})
            self.assertTrue(all(rule['protocol']==1 for chain in chains for rule in chain.get('rules',[])))
            self.assertNotIn('rules',next(c for c in chains if c['chain_type']==3))

    def test_crossplay_flag_cannot_be_accidentally_enabled_by_truthy_string(self):
        for value in ('false',1,None):
            with self.assertRaises(InternetError):runtime.configuration(ROOM,ROOM.coordinator,'id','name',crossplay=value)
            with self.assertRaises(InternetError):runtime.EasyTier(Path('.'),ROOM,host=True,crossplay=value)

    def test_connector_requires_exact_bootstrap_and_established_handshake(self):
        def connector(status=0, url=PUBLIC_BOOTSTRAP):
            return dict(url=dict(url=url), status=status)
        for status in (1, 2):
            self.assertFalse(runtime.bootstrap_connected(json.dumps([connector(status)]).encode(), ROOM))
        self.assertFalse(runtime.bootstrap_connected(b'[]', ROOM))
        self.assertTrue(runtime.bootstrap_connected(json.dumps([connector()]).encode(), ROOM))
        for rows in ([connector(True)], [connector(0.0)], [connector(3)],
                     [connector(url='tcp://1.2.3.4:11010')],
                     [connector(), connector()], [dict(url={}, status=0)], [None]):
            with self.subTest(rows=rows), self.assertRaises(InternetError):
                runtime.bootstrap_connected(json.dumps(rows).encode(), ROOM)
        for raw in (b'x' * 131073, b'{}', b'null', b'not json'):
            with self.assertRaises(InternetError): runtime.bootstrap_connected(raw, ROOM)

    def test_host_local_adapter_alone_cannot_publish_readiness(self):
        interface=LanInterface(ROOM.coordinator,24,'WePlay-test')
        progress=Mock()
        overlay=runtime.EasyTier(Path('.'),ROOM,host=True,interfaces=lambda:[interface],progress=progress)
        overlay.device_name=interface.name
        overlay.child=Mock();overlay.child.poll.return_value=None
        peers=json.dumps([row(ROOM.coordinator,'Local',interface.name)]).encode()
        states=iter((1,2,0,1))
        def query(*command):
            if command==('peer',):return peers
            self.assertEqual(command,('connector','list'))
            return json.dumps([dict(url=dict(url=PUBLIC_BOOTSTRAP),status=next(states))]).encode()
        overlay.query=query
        with patch.object(runtime.time,'sleep'):
            self.assertEqual(overlay.wait_ready(),interface)
        # A handshake establishes the tunnel; only the launcher can mark the
        # room ready after its coordinator/membership checks.
        self.assertEqual(progress.call_args_list,[unittest.mock.call('internet_connect')]*3+
                         [unittest.mock.call('internet_connected')])
        with self.assertRaises(InternetError) as error:overlay.snapshot()
        self.assertEqual(error.exception.code,'internet_relay_unavailable')

    def test_unreachable_host_relay_times_out_without_a_ready_event(self):
        progress=Mock();overlay=runtime.EasyTier(Path('.'),ROOM,host=True,progress=progress)
        overlay.snapshot=Mock(side_effect=InternetError('internet_relay_unavailable'))
        with patch.object(runtime.time,'monotonic',side_effect=[0,0,.5,1.1]),patch.object(runtime.time,'sleep'):
            with self.assertRaises(InternetError) as error:overlay.wait_ready(timeout=1)
        self.assertEqual(error.exception.code,'internet_relay_unavailable')
        self.assertNotIn(unittest.mock.call('internet_ready'),progress.call_args_list)

    def test_host_keeps_established_direct_peers_when_bootstrap_disconnects(self):
        interface = LanInterface(ROOM.coordinator, 24, 'WePlay-test')
        overlay = runtime.EasyTier(Path('.'), ROOM, host=True, interfaces=lambda: [interface])
        overlay.device_name = interface.name
        overlay.child = Mock(poll=Mock(return_value=None))
        guest = '10.203.77.2'
        own = row(ROOM.coordinator, 'Local', interface.name)
        rows = [own, row(guest)]
        bootstrap = [0]
        def query(*command):
            if command == ('peer',):
                return json.dumps(rows).encode()
            return json.dumps([dict(url=dict(url=PUBLIC_BOOTSTRAP), status=bootstrap[0])]).encode()
        overlay.query = query
        self.assertEqual(overlay.wait_ready(), interface)
        bootstrap[0] = 1
        self.assertEqual(overlay.snapshot(), (interface, {guest: 'p2p'}))
        rows[:] = [own]
        with self.assertRaisesRegex(InternetError, '^internet_relay_unavailable$'):
            overlay.snapshot()

    def test_route_overlap_discovered_during_start_fails_without_retry(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=True)
        overlay.snapshot = Mock(side_effect=InternetError('internet_network_overlap'))
        with patch.object(runtime.time, 'monotonic', side_effect=[0., 0., 1.2]), \
                patch.object(runtime.time, 'sleep') as delay, \
                self.assertRaisesRegex(InternetError, '^internet_network_overlap$'):
            overlay.wait_ready(timeout=1)
        overlay.snapshot.assert_called_once()
        delay.assert_not_called()

    def test_guest_still_requires_room_coordinator_not_only_relay(self):
        overlay=runtime.EasyTier(Path('.'),ROOM,host=False)
        interface=LanInterface(overlay.address,24,overlay.device_name)
        overlay.snapshot=Mock(side_effect=[(interface,{}),(interface,{ROOM.coordinator:'relay'})])
        with patch.object(runtime.time,'sleep'):
            self.assertEqual(overlay.wait_ready(),interface)
        self.assertEqual(overlay.snapshot.call_count,2)

    def test_core_exit_during_adapter_lookup_rejects_a_valid_but_old_snapshot(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=False)
        interface = LanInterface(overlay.address, 24, overlay.device_name)
        overlay.child = Mock(poll=Mock(side_effect=[None, 2]))
        overlay.interfaces = Mock(return_value=[interface])
        overlay.query = Mock(return_value=json.dumps([
            row(overlay.address, 'Local', overlay.device_name), row(ROOM.coordinator)]).encode())
        with self.assertRaisesRegex(InternetError, '^internet_disconnected$'):
            overlay.snapshot()
        overlay.interfaces.assert_called_once()

    def test_ready_snapshot_completed_after_deadline_is_rejected(self):
        progress = Mock()
        overlay = runtime.EasyTier(Path('.'), ROOM, host=False, progress=progress)
        interface = LanInterface(overlay.address, 24, overlay.device_name)
        elapsed = [0.]

        def snapshot():
            elapsed[0] = 1.1
            return interface, {ROOM.coordinator: 'p2p'}

        overlay.snapshot = snapshot
        with patch.object(runtime.time, 'monotonic', side_effect=lambda: elapsed[0]), \
                self.assertRaisesRegex(InternetError, '^internet_connect_timeout$'):
            overlay.wait_ready(timeout=1)
        progress.assert_called_once_with('internet_connect')

    def test_overlay_interface_is_validated_even_on_pc_with_many_adapters(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=False)
        interface = LanInterface(overlay.address, 24, overlay.device_name)
        overlay.child = Mock(poll=Mock(return_value=None))
        overlay.query = Mock(return_value=json.dumps([
            row(overlay.address, 'Local', overlay.device_name), row(ROOM.coordinator)]).encode())
        physical = [LanInterface(f'192.168.{index}.2', 24, f'Adapter {index:02}', True)
                    for index in range(17)]
        records = [vars(item) for item in [*physical, interface]]
        with patch.object(sys, 'platform', 'win32'), \
                patch('windows_system.command', return_value=json.dumps(records).encode()):
            self.assertEqual(overlay.snapshot(), (interface, {ROOM.coordinator: 'p2p'}))

    def test_duplicate_address_on_different_devices_is_detected_as_overlap(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=False)
        interface = LanInterface(overlay.address, 24, overlay.device_name)
        competing = LanInterface(overlay.address, 24, 'Other adapter')
        overlay.child = Mock(poll=Mock(return_value=None))
        overlay.query = Mock(return_value=json.dumps([
            row(overlay.address, 'Local', overlay.device_name), row(ROOM.coordinator)]).encode())
        records = [vars(competing), vars(interface)]
        with patch.object(sys, 'platform', 'win32'), \
                patch('windows_system.command', return_value=json.dumps(records).encode()), \
                self.assertRaisesRegex(InternetError, '^internet_network_overlap$'):
            overlay.snapshot()

    def test_point_to_point_adapter_with_host_route_can_conflict_with_tunnel(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=False)
        interface = LanInterface(overlay.address, 24, overlay.device_name)
        competing = dict(address=overlay.address, prefix_length=32,
                         name='Point-to-point VPN', default_route=False)
        overlay.child = Mock(poll=Mock(return_value=None))
        overlay.query = Mock(return_value=json.dumps([
            row(overlay.address, 'Local', overlay.device_name), row(ROOM.coordinator)]).encode())
        records = [competing, vars(interface)]
        with patch.object(sys, 'platform', 'win32'), \
                patch('windows_system.command', return_value=json.dumps(records).encode()), \
                self.assertRaisesRegex(InternetError, '^internet_network_overlap$'):
            overlay.snapshot()

    def test_guest_retries_address_collision_after_reaping_original_overlay(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            jobs = [Mock(), Mock()]
            for job in jobs:
                job.start.return_value = Mock(poll=Mock(return_value=0))
            factory = Mock(side_effect=jobs)
            admin = (patch('ctypes.windll.shell32.IsUserAnAdmin', return_value=1)
                     if os.name == 'nt' else nullcontext())
            # The RPC portal probe would otherwise bind a real loopback socket.
            probe = MagicMock()
            probe.__enter__.return_value.getsockname.return_value = ('127.0.0.1', 47001)
            with patch.object(runtime.secrets, 'randbelow', return_value=0), admin, \
                    patch.object(runtime, 'verify_runtime', return_value=root), \
                    patch.object(runtime.socket, 'socket', return_value=probe), \
                    patch('windows_system.remove_adapter'):
                overlay = runtime.EasyTier(root, ROOM, host=False, job_factory=factory)
                first = overlay.address
                def ready():
                    if factory.call_count == 1:
                        raise InternetError('internet_address_conflict')
                    return LanInterface(overlay.address, 24, overlay.device_name)
                overlay.wait_ready = ready
                try:
                    interface = overlay.start()
                    self.assertEqual(interface.address, '10.203.77.3')
                    self.assertNotEqual(interface.address, first)
                    jobs[0].close.assert_called_once()
                    jobs[1].close.assert_not_called()
                    self.assertEqual(len(list((root / 'LocalData').glob('easytier-*'))), 1)
                finally:
                    overlay.close()
            self.assertEqual(list((root / 'LocalData').iterdir()), [])

    def test_status_query_cannot_request_secret_bearing_commands(self):
        overlay=runtime.EasyTier(Path('.'),ROOM,host=True)
        for command in (('node',),('config',),('connector','add')):
            with self.assertRaises(InternetError):overlay.query(*command)

    def test_room_policy_denies_other_services_ipv6_and_forwarding(self):
        for address in (ROOM.coordinator,'10.203.77.2'):
            config=tomllib.loads(runtime.configuration(ROOM,address,'id','WePlay-id'))
            chains=config['acl']['acl_v1']['chains']
            self.assertEqual({c['chain_type'] for c in chains},{1,2,3})
            self.assertTrue(all(c['enabled'] and c['default_action']==2 for c in chains))
            forward=next(c for c in chains if c['chain_type']==3)
            self.assertNotIn('rules',forward)
            inbound=next(c for c in chains if c['chain_type']==1)
            for rule in inbound['rules']:
                self.assertEqual(rule['destination_ips'],[address+'/32'])
                self.assertEqual(rule['source_ips'],[ROOM.subnet])
                self.assertFalse(set(rule['ports'])&{'22','135','139','445','3389','5985'})
            self.assertFalse(config['flags']['enable_ipv6'])
            self.assertTrue(config['flags']['disable_kcp_input'])
            self.assertTrue(config['flags']['disable_quic_input'])
        with self.assertRaises(InternetError):runtime.configuration(ROOM,'192.168.0.1','id','WePlay-id')

    def test_explicit_ipv6_direct_host_has_matching_underlay_listener(self):
        room = Room(ROOM.room_id, ROOM.secret, ROOM.subnet, 'direct',
                    ('udp://[2001:db8::2]:21010',))
        host = tomllib.loads(runtime.configuration(room, room.coordinator, 'host-fixture', 'WePlay-host'))
        guest = tomllib.loads(runtime.configuration(room, '10.203.77.2', 'guest-fixture', 'WePlay-guest'))
        self.assertIn('udp://[::]:11010', host['listeners'])
        self.assertNotIn('tcp://[::]:11010', host['listeners'])
        self.assertNotIn('udp://[::]:11010', guest['listeners'])
        self.assertFalse(host['flags']['enable_ipv6'])

    def test_direct_room_host_does_not_connect_to_its_own_advertised_endpoint(self):
        room = Room(ROOM.room_id, ROOM.secret, ROOM.subnet, 'direct', ('tcp://192.0.2.10:21010',))
        host = tomllib.loads(runtime.configuration(room, room.coordinator, 'host-fixture', 'WePlay-host'))
        guest = tomllib.loads(runtime.configuration(room, '10.203.77.2', 'guest-fixture', 'WePlay-guest'))
        self.assertNotIn('peer', host)
        self.assertEqual(guest['peer'], [{'uri': room.bootstrap[0]}])

    def test_config_is_private_encrypted_and_has_no_exit_routes_or_broadcast_capture(self):
        text = runtime.configuration(ROOM, ROOM.coordinator, 'id', 'WePlay-id')
        config = tomllib.loads(text)
        self.assertEqual(config['network_identity']['network_secret'], ROOM.secret)
        self.assertFalse(config['dhcp'])
        self.assertEqual(config['routes'], [ROOM.subnet])
        for field in ('enable_exit_node', 'accept_dns', 'enable_udp_broadcast_relay'):
            self.assertFalse(config['flags'][field])
        self.assertTrue(config['flags']['enable_encryption'])
        self.assertFalse(config['flags']['p2p_only'])
        self.assertNotIn('proxy_network', config)
        self.assertNotIn('vpn_portal_config', config)
        direct = Room(ROOM.room_id, ROOM.secret, ROOM.subnet, 'direct', ('udp://1.2.3.4:11010',))
        config = tomllib.loads(runtime.configuration(direct, ROOM.coordinator, 'id', 'WePlay-id'))
        self.assertTrue(config['flags']['p2p_only'])
        self.assertEqual(config['stun_servers'], [])
        self.assertEqual(config['stun_servers_v6'], [])

    def test_environment_cannot_override_config_or_dll_search(self):
        with patch.dict(os.environ, {'ET_CONFIG_SERVER': 'untrusted', 'ET_NETWORK_SECRET': 'no',
                                     'RUST_LOG': 'trace', 'PYTHONPATH': 'untrusted', 'PATH': 'untrusted'}):
            actual = runtime.clean_environment()
        self.assertFalse(any(k.upper().startswith(('ET_', 'RUST_', 'PYTHON')) for k in actual))
        self.assertNotIn('untrusted', actual['PATH'])

    def test_cli_snapshot_accepts_local_direct_and_relay_but_excludes_bootstrap(self):
        rows = [row('10.203.77.2', 'Local', 'WePlay-id'), row(ROOM.coordinator),
                row('10.203.77.3', 'relay(2)'), dict(ipv4='', cost='p2p')]
        address, peers = runtime.peer_snapshot(json.dumps(rows).encode(), ROOM, 'WePlay-id')
        self.assertEqual(address, '10.203.77.2')
        self.assertEqual(peers, {ROOM.coordinator: 'p2p', '10.203.77.3': 'relay'})

    def test_cli_snapshot_accepts_two_digit_relay_costs_starting_with_one(self):
        host = row(ROOM.coordinator, 'Local', 'WePlay-test')
        guest = '10.203.77.2'
        for cost in ('relay(10)', 'relay(19)'):
            data = json.dumps([host, row(guest, cost)]).encode()
            self.assertEqual(runtime.peer_snapshot(data, ROOM, 'WePlay-test'),
                             (ROOM.coordinator, {guest: 'relay'}))

    def test_snapshot_rejects_a_wrong_instance_and_the_own_address_only_while_joining(self):
        local = row('10.203.77.2', 'Local', 'WePlay-id')
        for rows in ([], [local, local],
                     [row('10.203.77.2', 'Local', 'SomeoneElse')],
                     [local, row(ROOM.coordinator, 'Local')]):
            with self.assertRaises(InternetError): runtime.peer_snapshot(json.dumps(rows).encode(), ROOM, 'WePlay-id')
        taken = json.dumps([local, row(ROOM.coordinator), row(local['ipv4'])]).encode()
        with self.assertRaises(InternetError) as error:
            runtime.peer_snapshot(taken, ROOM, 'WePlay-id')
        self.assertEqual(error.exception.code, 'internet_address_conflict')
        expected = local['ipv4'], {ROOM.coordinator: 'p2p'}
        self.assertEqual(runtime.peer_snapshot(taken, ROOM, 'WePlay-id', joined=True), expected)
        # What another member writes into its own row never ends the room for the others.
        for foreign in (row('192.168.1.20'), dict(row('10.203.77.9'), cidr='10.203.77.9/16'), row(ROOM.coordinator),
                        dict(row('10.203.77.9'), cost=7), dict(row('10.203.77.9'), ipv4=['x']), 'text'):
            rows = json.dumps([local, row(ROOM.coordinator), foreign]).encode()
            self.assertEqual(runtime.peer_snapshot(rows, ROOM, 'WePlay-id'), expected)
        with self.assertRaises(InternetError): runtime.peer_snapshot(b'x' * 131073, ROOM, 'WePlay-id')

    def test_runtime_integrity_includes_dlls_and_rejects_extra_packet_library(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); directory = root / 'Runtime/easytier'; directory.mkdir(parents=True)
            files = {}
            for name in ('easytier-core.exe', 'easytier-cli.exe', 'wintun.dll', *runtime.REQUIRED_NOTICES):
                data = name.encode(); (directory / name).write_bytes(data)
                files[name] = hashlib.sha256(data).hexdigest()
            lock = root / 'lock.json'; lock.write_text(json.dumps(dict(format='weplay-easytier-runtime-v1', files=files)))
            with patch.object(runtime, 'LOCK', lock):
                self.assertEqual(runtime.verify_runtime(root), directory)
                (directory / 'Packet.dll').write_bytes(b'extra')
                with self.assertRaises(InternetError): runtime.verify_runtime(root)
                (directory / 'Packet.dll').unlink()
                (directory / 'GPL-3.0.txt').write_bytes(b'modified notice')
                with self.assertRaises(InternetError): runtime.verify_runtime(root)
                (directory / 'GPL-3.0.txt').write_bytes(b'GPL-3.0.txt')
                (directory / 'wintun.dll').write_bytes(b'modified')
                with self.assertRaises(InternetError): runtime.verify_runtime(root)

    def test_runtime_mismatch_reports_only_counts_and_fixed_hints(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); directory = root / 'Runtime/easytier'; directory.mkdir(parents=True)
            files = {}
            for name in ('easytier-core.exe', 'easytier-cli.exe', 'wintun.dll', *runtime.REQUIRED_NOTICES):
                data = name.encode(); (directory / name).write_bytes(data)
                files[name] = hashlib.sha256(data).hexdigest()
            lock = root / 'lock.json'; lock.write_text(json.dumps(dict(format='weplay-easytier-runtime-v1', files=files)))
            def mismatch():
                with self.assertRaises(runtime.RuntimeInventoryMismatch) as error:
                    runtime.verify_runtime(root)
                self.assertEqual(error.exception.code, 'internet_runtime_invalid')
                self.assertIsNone(error.exception.__context__)
                return error.exception.inventory
            with patch.object(runtime, 'LOCK', lock):
                (directory / 'private-player-hashes.txt').write_bytes(b'x')
                self.assertEqual(mismatch(), {'missing': 0, 'modified': 0, 'unexpected': 1,
                                              'areas': ['easytier_runtime']})
                (directory / 'private-player-hashes.txt').unlink()
                (directory / '.hidden').write_bytes(b'x'); (directory / 'nested').mkdir()
                self.assertEqual(mismatch(), {'missing': 0, 'modified': 0, 'unexpected': 2,
                    'areas': ['easytier_runtime', 'easytier_hidden_file', 'easytier_subfolder']})
                (directory / '.hidden').unlink(); (directory / 'nested').rmdir()
                (directory / 'wintun.dll').rename(directory / 'tmp.dll')
                (directory / 'tmp.dll').rename(directory / 'Wintun.dll')
                # Only the spelling differs: the pinned file, accepted.
                self.assertEqual(runtime.verify_runtime(root), directory)
                (directory / 'Wintun.dll').write_bytes(b'changed')
                self.assertEqual(mismatch(), {'missing': 0, 'modified': 1, 'unexpected': 0,
                                              'areas': ['easytier_runtime', 'easytier_name_case']})
                (directory / 'Wintun.dll').write_bytes(b'wintun.dll')
                (directory / 'Wintun.dll').rename(directory / 'tmp.dll')
                (directory / 'tmp.dll').rename(directory / 'wintun.dll')
                # The reported field case: every pinned name with capitals stored in lower case.
                for name in files:
                    if name != name.lower():
                        (directory / name).rename(directory / 'tmp.bin')
                        (directory / 'tmp.bin').rename(directory / name.lower())
                self.assertEqual(runtime.verify_runtime(root), directory)
                for name in files:
                    if name != name.lower():
                        (directory / name.lower()).rename(directory / 'tmp.bin')
                        (directory / 'tmp.bin').rename(directory / name)
                (directory / 'GPL-3.0.txt').unlink(); (directory / 'easytier-cli.exe').write_bytes(b'changed')
                self.assertEqual(mismatch(), {'missing': 1, 'modified': 1, 'unexpected': 0,
                                              'areas': ['easytier_runtime']})
                self.assertNotIn('private', json.dumps(mismatch()))

    def test_incomplete_notice_set_cannot_be_redefined_as_a_valid_runtime(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);directory=root/'Runtime/easytier';directory.mkdir(parents=True)
            files={}
            for name in ('easytier-core.exe','easytier-cli.exe','wintun.dll',*runtime.REQUIRED_NOTICES):
                if name=='GPL-3.0.txt':continue
                raw=name.encode();(directory/name).write_bytes(raw)
                files[name]=hashlib.sha256(raw).hexdigest()
            lock=root/'lock.json';lock.write_text(json.dumps({'format':'weplay-easytier-runtime-v1','files':files}))
            with patch.object(runtime,'LOCK',lock),self.assertRaises(InternetError):
                runtime.verify_runtime(root)

    def test_child_start_failure_closes_job_and_removes_own_secret_config(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); directory = root / 'Runtime/easytier'; directory.mkdir(parents=True)
            job = Mock(); job.start.side_effect = OSError('fixture failure')
            overlay = runtime.EasyTier(root, ROOM, host=True, job_factory=lambda: job)
            def spawn(arguments, **options):
                self.assertNotIn(ROOM.secret, repr(arguments))
                self.assertNotIn(ROOM.secret, repr(options))
                config = Path(arguments[arguments.index('-c') + 1])
                self.assertEqual(tomllib.loads(config.read_text())['network_identity']['network_secret'], ROOM.secret)
                raise OSError('fixture failure')
            job.start.side_effect = spawn
            admin = patch('ctypes.windll.shell32.IsUserAnAdmin', return_value=1) if os.name == 'nt' else nullcontext()
            with patch.object(runtime, 'verify_runtime', return_value=directory), \
                    admin, patch.object(runtime.socket, 'socket') as probe:
                probe.return_value.__enter__.return_value.getsockname.return_value=('127.0.0.1',12345)
                with self.assertRaises(OSError): overlay.start()
            job.close.assert_called_once()
            self.assertEqual(list((root / 'LocalData').iterdir()), [])
            overlay.close()  # Repeated cleanup does not touch another process.

    def test_readiness_cancellation_and_early_process_exit_do_not_continue(self):
        overlay = runtime.EasyTier(Path('.'), ROOM, host=True, cancel_check=Mock(side_effect=RuntimeError('cancelled')))
        with self.assertRaisesRegex(RuntimeError, 'cancelled'): overlay.wait_ready()
        overlay.cancel_check = None
        with self.assertRaises(InternetError) as error: overlay.snapshot()
        self.assertEqual(error.exception.code, 'internet_disconnected')

    @unittest.skipUnless(os.name == 'nt', 'Windows adapter removal')
    def test_close_removes_only_owned_adapter_after_child_exit_and_preserves_other_files(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);data=root/'LocalData';data.mkdir();other=data/'keep.txt';other.write_bytes(b'personal fixture')
            overlay=runtime.EasyTier(root,ROOM,host=True);overlay.private=data/'easytier-fixture';overlay.private.mkdir()
            (overlay.private/'network.toml').write_text('private fixture',encoding='utf-8')
            child=Mock();child.poll.return_value=None;overlay.child=child;overlay.job=Mock()
            def remove(bundle,name,address):
                child.wait.assert_called_once_with(timeout=10)
                self.assertEqual((bundle,name,address),(root,overlay.device_name,overlay.address))
                self.assertNotIn(ROOM.secret,repr((bundle,name,address)))
            with patch('windows_system.remove_adapter',side_effect=remove) as cleanup:
                overlay.close();overlay.close();cleanup.assert_called_once()
            self.assertEqual(other.read_bytes(),b'personal fixture');self.assertIsNone(overlay.private)

    @unittest.skipUnless(os.name == 'nt', 'Windows adapter removal')
    def test_failed_adapter_cleanup_still_reclaims_private_room_config(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder);data=root/'LocalData';data.mkdir()
            overlay=runtime.EasyTier(root,ROOM,host=True);overlay.private=data/'easytier-fixture';overlay.private.mkdir()
            config=overlay.private/'network.toml';config.write_text('private fixture',encoding='utf-8')
            overlay.child=Mock();overlay.child.poll.return_value=0
            with patch('windows_system.remove_adapter', side_effect=[ValueError(), ValueError(), None]) as remove:
                with self.assertRaisesRegex(InternetError,'cleanup_failed'):overlay.close()
                self.assertFalse(config.exists())
                self.assertIsNone(overlay.private)
                overlay.close()
                overlay.close()
            self.assertEqual(remove.call_count, 3)

    def test_close_retains_unreaped_child_and_retries_before_removing_adapter(self):
        with tempfile.TemporaryDirectory() as folder:
            overlay = runtime.EasyTier(Path(folder), ROOM, host=True)
            child = overlay.child = Mock()
            child.poll.return_value = None
            child.wait.side_effect = [subprocess.TimeoutExpired('core', 10), subprocess.TimeoutExpired('core', 5), 0]
            with patch('windows_system.remove_adapter') as remove:
                with self.assertRaises(subprocess.TimeoutExpired):
                    overlay.close()
                self.assertIs(overlay.child, child)
                child.kill.assert_called_once()
                remove.assert_not_called()
                child.poll.return_value = 0
                overlay.close()
            self.assertIsNone(overlay.child)
            self.assertEqual(remove.call_count, int(os.name == 'nt'))


if __name__ == '__main__': unittest.main()
