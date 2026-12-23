"""Own one pinned EasyTier child, without a system service or account state."""
import json
import ipaddress
import os
from pathlib import Path
import secrets
import re
import shutil
import socket
import subprocess
import tempfile
import time
import uuid
from urllib.parse import urlsplit

import compatibility
from internet_room import InternetError, select_interface
from lobby_directory import private_address
from lan_child_job import ServiceJob
from lan_interfaces import enumerate_interfaces

LOCK = Path(__file__).with_name('easytier-runtime.json')
LINUX_LOCK = Path(__file__).with_name('easytier-linux-runtime.json')
REQUIRED_NOTICES = frozenset(('GPL-3.0.txt', 'LGPL-3.0.txt',
                             'THIRD-PARTY-NOTICES.txt', 'WINTUN-LICENSE.txt'))
# Native peer sockets and the bounded WePlay coordinator/discovery services.
GAME_UDP_PORTS = (3074, 6200, 9103)
ROOM_UDP_PORTS = (*GAME_UDP_PORTS, 9111, 9112)
CROSSPLAY_TCP_PORT = 9113


def room_acl(room, address, *, crossplay=False):
    """Receiver-enforced policy, independent of the other player's launcher.

    Keep forwarding and IPv6 closed. Responses to explicitly permitted outgoing
    connections use EasyTier's reverse-flow tracking, not an ephemeral-port range.
    """
    if type(crossplay) is not bool:
        raise InternetError('internet_runtime_invalid')
    local = ipaddress.IPv4Address(address)
    if local not in room.network or local in (room.network.network_address, room.network.broadcast_address):
        raise InternetError('internet_adapter_invalid')
    quote = json.dumps
    lines = []
    for kind, name in ((1, 'inbound'), (2, 'outbound'), (3, 'forward')):
        lines += ['[[acl.acl_v1.chains]]', f'name = "weplay-{name}"',
                  f'chain_type = {kind}', 'enabled = true', 'default_action = 2']
        if kind == 3:
            continue
        source = room.subnet if kind == 1 else address + '/32'
        target = address + '/32' if kind == 1 else room.subnet
        rules = [] if crossplay else [(2, ROOM_UDP_PORTS, source, target)]
        if kind == 2 or address == room.coordinator:
            tcp_ports = (CROSSPLAY_TCP_PORT,) if crossplay else (9110,)
            rules.append((1, tcp_ports, source, target if kind == 1 else room.coordinator + '/32'))
        for protocol, ports, src, dst in rules:
            lines += ['[[acl.acl_v1.chains.rules]]', f'name = "weplay-{name}-{protocol}"',
                      'priority = 1000', 'enabled = true', 'action = 1', f'protocol = {protocol}',
                      'ports = ' + quote([str(p) for p in ports]),
                      'source_ips = ' + quote([src]), 'destination_ips = ' + quote([dst]),
                      'stateful = false']
        if kind == 2:
            # Replies originate from these fixed service sockets and target
            # the caller's ephemeral port. Do not open an inbound port range.
            replies=[] if crossplay else [(2,ROOM_UDP_PORTS)]
            if address == room.coordinator:
                replies.append((1,(CROSSPLAY_TCP_PORT,) if crossplay else (9110,)))
            for protocol,ports in replies:
                lines += ['[[acl.acl_v1.chains.rules]]',f'name = "weplay-reply-{protocol}"',
                          'priority = 900','enabled = true','action = 1',f'protocol = {protocol}',
                          'source_ports = '+quote([str(p) for p in ports]),
                          'source_ips = '+quote([address+'/32']),
                          'destination_ips = '+quote([room.subnet]),'stateful = false']
    return '\n'.join(lines) + '\n'


def verify_runtime(root):
    directory = compatibility.plain(Path(root) / 'Runtime/easytier')
    return verify_directory(directory)


class RuntimeInventoryMismatch(InternetError):
    """The runtime folder differs from the pinned lock.

    Diagnostics get counts and fixed hint categories only, never entry names:
    a stray user file name must not leave the computer in a shared report.
    """

    def __init__(self, missing, modified, unexpected, areas):
        super().__init__('internet_runtime_invalid')
        self.inventory = {'missing': missing, 'modified': modified, 'unexpected': unexpected,
                          'areas': ['easytier_runtime', *sorted(areas)]}


HIDDEN_OR_SYSTEM = 0x2 | 0x4  # FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM


def runtime_differences(directory, files):
    """Count every difference instead of stopping at the first one."""
    entries = {p.name: p for p in directory.iterdir()}
    folded = {}
    for name in entries:
        folded.setdefault(name.casefold(), []).append(name)
    missing = modified = unexpected = 0
    areas = set()
    matched = set()
    for name, digest in files.items():
        if name in entries:
            matched.add(name)
            path = compatibility.plain(entries[name])
            if not path.is_file() or compatibility.digest(path) != digest:
                modified += 1
            continue
        variants = [other for other in folded.get(name.casefold(), ()) if other not in files]
        if variants:
            # Windows opens the file anyway; only the stored spelling differs.
            # A copy whose only difference is the spelling (for example an
            # installation whose files were written in lower case) is the
            # pinned runtime; a different content still is a modification.
            matched.update(variants)
            path = compatibility.plain(entries[variants[0]])
            if len(variants) != 1 or not path.is_file() or compatibility.digest(path) != digest:
                modified += 1
                areas.add('easytier_name_case')
        else:
            missing += 1
    for name, path in entries.items():
        if name in matched:
            continue
        unexpected += 1
        try:
            info = path.lstat()
            if path.is_dir():
                areas.add('easytier_subfolder')
            if getattr(info, 'st_file_attributes', 0) & HIDDEN_OR_SYSTEM or name.startswith('.'):
                areas.add('easytier_hidden_file')
        except OSError:
            pass
    return missing, modified, unexpected, areas


def verify_directory(directory):
    directory = compatibility.plain(directory)
    differences = None
    try:
        linux = (directory / 'easytier-core').is_file()
        manifest = json.loads((LINUX_LOCK if linux else LOCK).read_text(encoding='utf-8'))
        files = manifest['files']
        required = REQUIRED_NOTICES - {'WINTUN-LICENSE.txt'} if linux else REQUIRED_NOTICES
        if (manifest['format'] != 'weplay-easytier-runtime-v1' or not isinstance(files, dict)
                or not required.issubset(files) or
                any('/' in name or '\\' in name or ':' in name or name in ('.', '..') for name in files)):
            raise ValueError()
        binaries = {'easytier-core', 'easytier-cli'} if linux else {'easytier-core.exe', 'easytier-cli.exe', 'wintun.dll'}
        if not binaries <= set(files):
            raise ValueError()
        differences = runtime_differences(directory, files)
    except (OSError, ValueError, KeyError, TypeError):
        raise InternetError('internet_runtime_invalid') from None
    if any(differences[:3]):
        # Raised outside the handler so the report keeps this kind, not a
        # chained ValueError.
        raise RuntimeInventoryMismatch(*differences)
    return directory


def clean_environment():
    # CLI env options otherwise override the protected config. No PYTHONPATH,
    # external DLL search folders or caller-supplied EasyTier configuration.
    environment = {k: v for k, v in os.environ.items()
                   if not k.upper().startswith(('ET_', 'RUST_', 'PYTHON'))}
    system = os.environ.get('SystemRoot', r'C:\Windows')
    environment['PATH'] = str(Path(system) / 'System32') if os.name == 'nt' else '/usr/sbin:/usr/bin:/sbin:/bin'
    if os.name == 'posix':
        for name in list(environment):
            if name.startswith(('LD_', 'DYLD_')): del environment[name]
    return environment


def configuration(room, address, instance_id, device_name, *, crossplay=False):
    # JSON strings are valid TOML basic strings for these strictly validated
    # values. No invitation text is interpreted as TOML or a shell command.
    quote = json.dumps
    direct_host = room.mode == 'direct' and address == room.coordinator
    listeners = ['udp://0.0.0.0:11010', 'tcp://0.0.0.0:11010']
    if direct_host:
        endpoints = [urlsplit(peer) for peer in room.bootstrap]
        protocols = {peer.scheme for peer in endpoints if ipaddress.ip_address(peer.hostname).version == 6}
        # Explicit IPv6 transport for the requested protocol. Overlay IPv6
        # and automatic dual-stack listening remain disabled below.
        listeners.extend(f'{protocol}://[::]:11010' for protocol in sorted(protocols))
    lines = [f'instance_id = {quote(instance_id)}', f'instance_name = {quote(device_name)}',
             f'hostname = {quote(device_name)}', f'ipv4 = {quote(address + "/24")}',
             'dhcp = false', f'routes = [{quote(room.subnet)}]',
             f'listeners = {quote(listeners)}']
    if room.mode == 'direct':
        # A direct room must not quietly depend on the compiled-in STUN list.
        lines += ['stun_servers = []', 'stun_servers_v6 = []']
    lines += ['[network_identity]', f'network_name = {quote("weplay-" + room.room_id)}',
              f'network_secret = {quote(room.secret)}']
    # A direct invitation advertises the host from the guest's perspective.
    for peer in (() if direct_host else room.bootstrap):
        lines += ['[[peer]]', f'uri = {quote(peer)}']
    flags = dict(dev_name=device_name, default_protocol='udp', enable_encryption=True,
                 encryption_algorithm='aes-gcm', enable_exit_node=False, accept_dns=False,
                 no_tun=False, enable_udp_broadcast_relay=False, multi_thread=False,
                 relay_network_whitelist='', private_mode=room.mode == 'direct',
                 p2p_only=room.mode == 'direct', disable_upnp=True,
                 enable_kcp_proxy=False, enable_quic_proxy=False, bind_device=True,
                 enable_ipv6=False, disable_kcp_input=True, disable_quic_input=True,
                 disable_relay_kcp=True, disable_relay_quic=True)
    lines += ['[flags]'] + [f'{k} = {str(v).lower() if isinstance(v, bool) else quote(v)}' for k, v in flags.items()]
    return '\n'.join(lines) + '\n' + room_acl(room, address,crossplay=crossplay)


def peer_snapshot(raw, room, device_name, *, joined=False):
    """(own address, {peer address: 'p2p'|'relay'}) of a verified own row.

    Every member writes its own row, so a row this room cannot use (another subnet or netmask, an address already
    listed) is left out: one member never ends the room for the others. Only while this computer is still joining
    is its own address in another row an error, because then it can take another one."""
    if not isinstance(raw, bytes) or len(raw) > 131072:
        raise InternetError('internet_status_invalid')
    try:
        rows = json.loads(raw)
        if not isinstance(rows, list) or not 1 <= len(rows) <= 256:
            raise ValueError()
        own = [r for r in rows if isinstance(r, dict) and r.get('cost') == 'Local']
        if len(own) != 1 or own[0].get('hostname') != device_name:
            raise ValueError()
        local = own[0]['ipv4']
        # A Local row's /24 must agree with the controller request as well.
        private_address(local)
        if own[0].get('cidr') != local + '/24' or not room.network.network_address < ipaddress.IPv4Address(local) < room.network.broadcast_address:
            raise ValueError()
        peers = {}
        for row in rows:
            if not isinstance(row, dict) or row is own[0] or not row.get('ipv4'):
                continue  # Shared bootstrap nodes have no virtual game address.
            address = row['ipv4']
            if address == local:
                if not joined:
                    raise InternetError('internet_address_conflict')
                continue
            try:
                private_address(address)
                usable = ipaddress.IPv4Address(address) in room.network and address not in peers
            except (ValueError, TypeError):
                continue
            cost = row.get('cost')
            if (not usable or row.get('cidr') != address + '/24' or not isinstance(cost, str) or
                    not (cost == 'p2p' or re.fullmatch(r'relay\((?:[2-9]|[1-9][0-9])\)', cost))):
                continue
            peers[address] = 'p2p' if cost == 'p2p' else 'relay'
        return local, peers
    except InternetError:
        raise
    except (ValueError, TypeError, KeyError, UnicodeError):
        raise InternetError('internet_status_invalid') from None


def bootstrap_connected(raw, room):
    """Pinned 2.6.4 ConnectorStatus: CONNECTED=0, DISCONNECTED=1, CONNECTING=2.

    A local adapter, a DNS answer or a TCP listener does not establish an
    EasyTier handshake. Only our configured connector's live state counts.
    """
    if not isinstance(raw, bytes) or len(raw) > 131072:
        raise InternetError('internet_status_invalid')
    try:
        rows = json.loads(raw)
        if not isinstance(rows, list) or len(rows) > 256:
            raise ValueError()
        seen = set()
        connected = False
        for row in rows:
            url = row['url']['url']
            status = row['status']
            if (url not in room.bootstrap or url in seen or
                    type(status) is not int or status not in (0, 1, 2)):
                raise ValueError()
            seen.add(url)
            connected |= status == 0
        return connected
    except (ValueError, TypeError, KeyError, UnicodeError):
        raise InternetError('internet_status_invalid') from None


def refresh_snapshot(overlay, checkpoint):
    """Retry a transient local query failure without publishing stale peers."""
    try:
        return overlay.snapshot()
    except (OSError, subprocess.TimeoutExpired):
        checkpoint()
        return overlay.snapshot()


class EasyTier:
    def __init__(self, root, room, *, host, cancel_check=None, progress=None,
                 job_factory=ServiceJob, interfaces=None, private_parent=None,
                 crossplay=False):
        if type(crossplay) is not bool:
            raise InternetError('internet_runtime_invalid')
        self.root, self.room, self.host = Path(root), room, host
        self.cancel_check, self.progress = cancel_check, progress
        self.job_factory = job_factory
        self.interfaces = interfaces if interfaces is not None else lambda: enumerate_interfaces(include_all=True)
        self.private_parent = None if private_parent is None else Path(private_parent)
        self.crossplay = crossplay
        self.instance_id = str(uuid.uuid4())
        self.device_name = 'WePlay-' + self.instance_id[:8]
        self.address = str(room.network.network_address + (1 if host else secrets.randbelow(253) + 2))
        self.job = self.child = self.private = self.runtime = None
        self.adapter_pending = False
        self.bootstrap_verified = False
        self.joined = False
        self.portal = None

    def checkpoint(self, phase='internet_connect'):
        if self.cancel_check:
            self.cancel_check()
        if self.progress:
            self.progress(phase)

    def start(self):
        tried = set()
        for attempt in range(3):
            try:
                return self._start_once()
            except InternetError as error:
                if (self.host or error.code != 'internet_address_conflict' or attempt == 2
                        or self.child is not None or self.private is not None or self.job is not None
                        or self.adapter_pending):
                    raise
                tried.add(self.address)
                base = self.room.network.network_address
                addresses = (str(base + offset) for offset in range(2, 255))
                available = [address for address in addresses if address not in tried]
                self.address = available[secrets.randbelow(len(available))]

    def _start_once(self):
        self.bootstrap_verified = self.joined = False
        self.checkpoint()
        self.runtime = verify_runtime(self.root)
        import ctypes
        if os.name == 'nt' and not ctypes.windll.shell32.IsUserAnAdmin():
            raise InternetError('internet_admin_required')
        try:
            data = compatibility.plain(self.private_parent or self.root / 'LocalData')
            data.mkdir(exist_ok=True)
            # CPython 3.14 on Windows gives mode 0700 directories a protected
            # DACL for the current user and administrators. mkdtemp uses 0700.
            self.private = Path(tempfile.mkdtemp(prefix='easytier-', dir=data))
            config = self.private / 'network.toml'
            with config.open('x', encoding='utf-8') as stream:
                stream.write(configuration(self.room, self.address, self.instance_id, self.device_name,
                                           crossplay=self.crossplay))
            with socket.socket() as probe:
                probe.bind(('127.0.0.1', 0))
                self.portal = f'127.0.0.1:{probe.getsockname()[1]}'
            self.job = self.job_factory()
            self.child = self.job.start([str(self.runtime / ('easytier-core.exe' if os.name == 'nt' else 'easytier-core')), '-c', str(config),
                '--disable-env-parsing', '--rpc-portal', self.portal,
                '--rpc-portal-whitelist', '127.0.0.1/32', '--console-log-level', 'off', '--file-log-level', 'off'],
                cwd=self.private, env=clean_environment(), stdin=subprocess.DEVNULL,
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            return self.wait_ready()
        except BaseException as primary:
            try:
                self.close()
            except Exception as cleanup:
                if not hasattr(primary, 'add_note'):
                    raise primary from cleanup  # Python 3.10 on Linux
                primary.add_note('internet_cleanup_failed')
            raise

    def query(self, *command):
        # Only these two status commands are allowed. In particular, never read
        # `node` or `config`: they can contain the room secret.
        if command not in (('peer',), ('connector', 'list')):
            raise InternetError('internet_status_invalid')
        with tempfile.TemporaryFile(dir=self.private) as output:
            result = subprocess.run([str(self.runtime / ('easytier-cli.exe' if os.name == 'nt' else 'easytier-cli')), '-p', self.portal,
                '-i', self.instance_id, '-o', 'json', *command], cwd=self.private,
                env=clean_environment(), stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.DEVNULL,
                timeout=5 if os.name == 'posix' else 3,
                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            if result.returncode or output.tell() > 131072:
                raise InternetError('internet_status_invalid')
            output.seek(0)
            return output.read(131073)

    def alive(self):
        return self.child is not None and self.child.poll() is None

    def snapshot(self):
        child = self.child
        if not self.alive():
            raise InternetError('internet_disconnected')
        address, peers = peer_snapshot(self.query('peer'), self.room, self.device_name, joined=self.joined)
        if address != self.address:
            raise InternetError('internet_address_conflict')
        if self.room.mode == 'direct' and any(cost != 'p2p' for cost in peers.values()):
            raise InternetError('internet_direct_unavailable')
        interface = select_interface(self.room, address, self.device_name, self.interfaces())
        direct_room = bool(peers) and all(cost == 'p2p' for cost in peers.values())
        if self.host and self.room.mode == 'assisted' and (not self.bootstrap_verified or not direct_room):
            if not bootstrap_connected(self.query('connector', 'list'), self.room):
                raise InternetError('internet_relay_unavailable')
            self.bootstrap_verified = True
        if self.child is not child or not self.alive():
            raise InternetError('internet_disconnected')
        return interface, peers

    def wait_ready(self, timeout=45):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.checkpoint()
            try:
                interface, peers = self.snapshot()
                if time.monotonic() >= deadline:
                    break
                if self.host or self.room.coordinator in peers:
                    self.checkpoint('internet_connected')
                    self.joined = True
                    return interface
            except (InternetError, OSError, subprocess.TimeoutExpired) as error:
                if isinstance(error, InternetError) and error.code in (
                        'internet_disconnected', 'internet_address_conflict', 'internet_network_overlap'):
                    raise
            time.sleep(.2)
        code = ('internet_direct_unavailable' if self.room.mode == 'direct' else
                'internet_relay_unavailable' if self.host else 'internet_connect_timeout')
        raise InternetError(code) from None

    def close(self):
        job_error = None
        if self.job:
            try:self.job.close()
            except (OSError,subprocess.TimeoutExpired) as error:job_error=error
            else:self.job=None
        if self.child is not None:
            if os.name == 'nt':self.adapter_pending=True
            if self.child.poll() is None:self.child.terminate()
            try:self.child.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.child.kill()
                self.child.wait(timeout=5)
            self.child=None
        cleanup_error = None
        if self.adapter_pending:
            from windows_system import remove_adapter
            scope = {'crossplay': True} if self.crossplay else {}
            try:
                try:
                    remove_adapter(self.root, self.device_name, self.address, **scope)
                except (OSError, ValueError):
                    # The PnP adapter can remain briefly while the core exits.
                    time.sleep(.25)
                    remove_adapter(self.root, self.device_name, self.address, **scope)
            except (OSError, ValueError, subprocess.TimeoutExpired) as error:
                cleanup_error = error
            else:
                self.adapter_pending = False
        if self.private is not None:
            # Only our new, random, non-reparse directory may be removed.
            directory = compatibility.plain(self.private)
            parent = compatibility.plain(self.private_parent or self.root / 'LocalData')
            if directory.parent != parent or not directory.name.startswith('easytier-'):
                raise InternetError('internet_cleanup_failed')
            shutil.rmtree(directory)
            self.private = None
        if cleanup_error is not None:raise InternetError('internet_cleanup_failed') from cleanup_error
        if job_error is not None:raise job_error
