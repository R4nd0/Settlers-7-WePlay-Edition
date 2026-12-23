"""Narrow Windows UAC worker. Only the VPN child is elevated, never the game."""
import argparse
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import compatibility
from internet_room import AdapterNotReady, InternetError, parse, select_interface
from lan_interfaces import enumerate_interfaces

FORMAT = 'weplay-easytier-ipc-v1'


def inherit_private_access(directory):
    """Let files created by the elevated token retain the normal user's access.

    CPython's protected 0700 directory alone does not grant inheritable ACEs.
    Use the invoking token's user SID explicitly, with no Everyone/Users ACE.
    """
    api = winapi()
    api.GetCurrentProcess.restype = wintypes.HANDLE
    api.LocalFree.argtypes = [ctypes.c_void_p]; api.LocalFree.restype = ctypes.c_void_p
    security = ctypes.WinDLL('advapi32', use_last_error=True)
    for name,args in (
        ('OpenProcessToken',[wintypes.HANDLE,wintypes.DWORD,ctypes.POINTER(wintypes.HANDLE)]),
        ('GetTokenInformation',[wintypes.HANDLE,ctypes.c_int,ctypes.c_void_p,wintypes.DWORD,ctypes.POINTER(wintypes.DWORD)]),
        ('ConvertSidToStringSidW',[ctypes.c_void_p,ctypes.POINTER(wintypes.LPWSTR)]),
        ('ConvertStringSecurityDescriptorToSecurityDescriptorW',[wintypes.LPCWSTR,wintypes.DWORD,ctypes.POINTER(ctypes.c_void_p),ctypes.c_void_p]),
        ('SetFileSecurityW',[wintypes.LPCWSTR,wintypes.DWORD,ctypes.c_void_p])):
        function=getattr(security,name);function.argtypes=args;function.restype=wintypes.BOOL
    token=wintypes.HANDLE();sid_text=wintypes.LPWSTR();descriptor=ctypes.c_void_p()
    try:
        if not security.OpenProcessToken(api.GetCurrentProcess(),8,ctypes.byref(token)):raise OSError()
        size=wintypes.DWORD()
        security.GetTokenInformation(token,1,None,0,ctypes.byref(size))
        buffer=ctypes.create_string_buffer(size.value)
        if not security.GetTokenInformation(token,1,buffer,size.value,ctypes.byref(size)):raise OSError()
        sid=ctypes.cast(buffer,ctypes.POINTER(ctypes.c_void_p))[0]
        if not security.ConvertSidToStringSidW(sid,ctypes.byref(sid_text)):raise OSError()
        sddl='D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;'+sid_text.value+')'
        if not security.ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl,1,ctypes.byref(descriptor),None):raise OSError()
        if not security.SetFileSecurityW(str(directory),0x80000004,descriptor):raise OSError()
    except OSError:
        raise InternetError('internet_runtime_invalid') from None
    finally:
        if descriptor:api.LocalFree(descriptor)
        if sid_text:api.LocalFree(ctypes.cast(sid_text,ctypes.c_void_p))
        if token:api.CloseHandle(token)


def winapi():
    api = ctypes.WinDLL('kernel32', use_last_error=True)
    for name, args, result in (
        ('OpenProcess', [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD], wintypes.HANDLE),
        ('GetProcessTimes', [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4, wintypes.BOOL),
        ('QueryFullProcessImageNameW', [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR,
                                        ctypes.POINTER(wintypes.DWORD)], wintypes.BOOL),
        ('WaitForSingleObject', [wintypes.HANDLE, wintypes.DWORD], wintypes.DWORD),
        ('GetExitCodeProcess', [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)], wintypes.BOOL),
        ('CloseHandle', [wintypes.HANDLE], wintypes.BOOL)):
        function = getattr(api, name); function.argtypes = args; function.restype = result
    return api


def parent_process(pid):
    api = winapi()
    handle = api.OpenProcess(0x1000 | 0x100000, False, pid)  # query limited + synchronize
    if not handle:
        raise InternetError('internet_parent_invalid')
    try:
        times = [wintypes.FILETIME() for _ in range(4)]
        if not api.GetProcessTimes(handle, *(ctypes.byref(x) for x in times)):
            raise InternetError('internet_parent_invalid')
        capacity = wintypes.DWORD(32768); image = ctypes.create_unicode_buffer(capacity.value)
        if not api.QueryFullProcessImageNameW(handle, 0, image, ctypes.byref(capacity)):
            raise InternetError('internet_parent_invalid')
        stamp = (times[0].dwHighDateTime << 32) | times[0].dwLowDateTime
        return api, handle, stamp, Path(image.value)
    except BaseException:
        api.CloseHandle(handle)
        raise


class ShellExecuteInfo(ctypes.Structure):
    _fields_ = [('cbSize', wintypes.DWORD), ('fMask', wintypes.ULONG), ('hwnd', wintypes.HWND),
                ('lpVerb', wintypes.LPCWSTR), ('lpFile', wintypes.LPCWSTR),
                ('lpParameters', wintypes.LPCWSTR), ('lpDirectory', wintypes.LPCWSTR),
                ('nShow', ctypes.c_int), ('hInstApp', wintypes.HINSTANCE), ('lpIDList', ctypes.c_void_p),
                ('lpClass', wintypes.LPCWSTR), ('hkeyClass', wintypes.HKEY), ('dwHotKey', wintypes.DWORD),
                ('hIcon', wintypes.HANDLE), ('hProcess', wintypes.HANDLE)]


def elevate(python, script, request):
    function = ctypes.WinDLL('shell32', use_last_error=True).ShellExecuteExW
    function.argtypes = [ctypes.POINTER(ShellExecuteInfo)]; function.restype = wintypes.BOOL
    arguments = subprocess.list2cmdline(['-I', '-B', str(script), '--request', str(request)])
    info = ShellExecuteInfo(); info.cbSize = ctypes.sizeof(info)
    info.fMask = 0x40 | 0x100 | 0x400  # retain process handle, synchronous activation, no extra error UI
    info.lpVerb, info.lpFile, info.lpParameters = 'runas', str(python), arguments
    info.lpDirectory, info.nShow = str(python.parent), 0
    if not function(ctypes.byref(info)):
        code = ctypes.get_last_error()
        raise InternetError('internet_elevation_cancelled' if code == 1223 else 'internet_elevation_failed')
    if not info.hProcess:
        raise InternetError('internet_elevation_failed')
    return info.hProcess


# A lobby outlives a short outage: while EasyTier itself runs, the last verified state is published this long after a
# check that failed only because the relay was reconnecting or this PC was busy.
STATE_GRACE = 45.0
PASSING = ('internet_relay_unavailable', 'internet_status_invalid', 'internet_adapter_invalid')


def passing(error):
    """A failed check that says nothing final about the tunnel."""
    return isinstance(error, (OSError, subprocess.TimeoutExpired)) or getattr(error, 'code', None) in PASSING


class StateDelayed(InternetError):
    """The elevated worker is alive but its state file is old or locked (a slow PC)."""
    delayed = True


def write_state(directory, value):
    temporary = compatibility.plain(directory / 'state.new')
    with temporary.open('w', encoding='utf-8') as stream:
        json.dump(dict(value, written_monotonic_ns=time.monotonic_ns()), stream, separators=(',', ':'))
    # Windows file scanners/readers can briefly retain a non-delete-sharing
    # handle. Retrying the atomic replace keeps the previous complete state.
    deadline = time.monotonic() + 1
    while True:
        try:
            os.replace(temporary, directory / 'state.json')
            return
        except PermissionError:
            if time.monotonic() >= deadline: raise
            time.sleep(.02)


def firewall(root, key, interface=None, *, crossplay=False, prepare=False, listener=None):
    from windows_system import internet_firewall
    options = {}
    if crossplay: options['crossplay'] = True
    if prepare: options['prepare'] = True
    if listener is not None: options['listener'] = listener
    try:
        internet_firewall(root,key,interface,**options)
    except (OSError,ValueError,subprocess.TimeoutExpired):
        raise InternetError('internet_firewall_failed')


FIREWALL_RECORD = 'easytier-firewall-'
LEFTOVER_SECONDS = 3600


def firewall_record(root, nonce):
    """Written before the rules of a room are added and deleted after they were removed: names what to clean up."""
    return compatibility.plain(Path(root) / 'LocalData' / (FIREWALL_RECORD + nonce))


def remove_leftovers(root, *, now=None):
    """What a room left whose worker ended without its cleanup (power loss, ended process): its firewall rules, and
    its private folder with the room's secret. A folder in use is written every second; an hour of silence is an
    ended room. Nothing here stops a new room."""
    data = compatibility.plain(Path(root) / 'LocalData')
    now = time.time() if now is None else now
    try:
        entries = sorted(data.iterdir())
    except OSError:
        return
    for path in entries[:4096]:
        try:
            if now - path.lstat().st_mtime < LEFTOVER_SECONDS:
                continue
            path = compatibility.plain(path)
            nonce = path.name[len(FIREWALL_RECORD):]
            if path.name.startswith(FIREWALL_RECORD) and len(nonce) == 32 and not set(nonce) - set('0123456789abcdef'):
                if path.is_file():
                    firewall(root, nonce, crossplay=path.read_bytes() == b'crossplay')
                    path.unlink()
            elif path.name.startswith('easytier-') and path.is_dir():
                shutil.rmtree(path)
        except (OSError, ValueError):
            continue


def verify_worker(root, *, package=None, manifest=None):
    """Check every elevated import/interpreter against the shipped app package.

    The installed content manifest alone is insufficient for elevation because
    it could be changed together with a helper. No unverified installed script,
    DLL, embeddable-Python search file or bytecode cache enters the UAC worker.
    manifest: the package's manifest when the caller has just checked the package against it.
    """
    import install
    if package is None:
        module = Path(__file__).resolve()
        package = module.parents[2]
        if module.parent != package / 'Tools/installer':
            raise InternetError('internet_runtime_invalid')
    package=compatibility.plain(package)
    if manifest is None: manifest = install.package_manifest(package)
    expected = {('launcher/'+target).lower():manifest['files'][('tools/'+original).lower()]
                for original,target in install.launcher_sources(manifest)}
    expected['launcher/license.txt'] = manifest['files']['tools/license.txt']
    if manifest.get('platform_independent',False):
        import platform_standalone
        profile,_,adapter=platform_standalone.load(root)
        expected['launcher/weplay_network_policy.exe']=manifest['files']['payload/platform/weplay_network_policy.exe']
        expected[platform_standalone.RECORD.lower()]=compatibility.digest(root/platform_standalone.RECORD)
        if profile['edition']=='gold':
            expected[adapter.relative_to(root).as_posix().lower()]=manifest['files']['payload/gold/payload/weplay_gold_startup.dll']
    python = {key:digest for key,digest in manifest['files'].items() if key.startswith('runtime/python/')}
    if (not python or compatibility.inventory(root, ('Launcher',)) != expected or
            compatibility.inventory(root, ('Runtime/python',)) != python):
        raise InternetError('internet_runtime_invalid')
    net={key:digest for key,digest in manifest['files'].items() if key.startswith('runtime/dotnet/')}
    if manifest.get('windows_helpers',False) and (not net or compatibility.inventory(root,('Runtime/dotnet',))!=net):
        raise InternetError('internet_runtime_invalid')


class ElevatedEasyTier:
    def __init__(self, root, room, *, host, cancel_check=None, progress=None,crossplay=False,manifest=None):
        if type(crossplay) is not bool: raise InternetError('internet_runtime_invalid')
        self.root, self.room, self.host = Path(root), room, host
        self.manifest = manifest
        self.crossplay = crossplay
        self.address = self.device_name = None
        self.cancel_check, self.progress = cancel_check, progress
        self.private = self.handle = None
        self.nonce = secrets.token_hex(16)

    def checkpoint(self):
        if self.cancel_check: self.cancel_check()
        if self.progress: self.progress('internet_connect')

    def start(self):
        from easytier_runtime import verify_runtime
        verify_runtime(self.root)
        if self.manifest is None: verify_worker(self.root)
        else: verify_worker(self.root, manifest=self.manifest)
        python = compatibility.plain(self.root / 'Runtime/python/python.exe')
        script = compatibility.plain(self.root / 'Launcher/easytier_elevation.py')
        if not python.is_file() or not script.is_file():
            raise InternetError('internet_runtime_invalid')
        api, handle, stamp, _ = parent_process(os.getpid())
        api.CloseHandle(handle)
        self.checkpoint()
        data = compatibility.plain(self.root / 'LocalData'); data.mkdir(exist_ok=True)
        self.private = Path(tempfile.mkdtemp(prefix='easytier-uac-', dir=data))
        request = self.private / 'request.json'
        value = dict(format=FORMAT, root=str(self.root), room=self.room.token(), host=self.host,
                     parent_pid=os.getpid(), parent_start=stamp, nonce=self.nonce)
        if self.crossplay: value['crossplay'] = True
        try:
            inherit_private_access(self.private)
            with request.open('x', encoding='utf-8') as stream: json.dump(value, stream)
            self.handle = elevate(python, script, request)
            deadline = time.monotonic() + 65
            while time.monotonic() < deadline:
                self.checkpoint()
                try:
                    interface, peers = self.snapshot(wait_for_initial_state=True)
                except (FileNotFoundError, AdapterNotReady):
                    pass
                else:
                    if time.monotonic() >= deadline:
                        break
                    if self.host or self.room.coordinator in peers:
                        if self.cancel_check: self.cancel_check()
                        if self.progress: self.progress('internet_connected')
                        return interface
                if winapi().WaitForSingleObject(self.handle, 0) != 0x102:
                    raise InternetError('internet_elevation_failed')
                time.sleep(.2)
            raise InternetError('internet_connect_timeout')
        except BaseException as primary:
            try:
                self.close()
            except Exception:
                primary.add_note('internet_cleanup_failed')
            raise

    def alive(self):
        return self.handle is not None and winapi().WaitForSingleObject(self.handle, 0) == 0x102

    def hurry(self):
        """A peer is expected now (a guest connects): the worker looks often again for a while."""
        try:
            if self.private is not None: (self.private / 'look').touch()
        except OSError: pass

    def snapshot(self, *, wait_for_initial_state=False):
        if self.private is None:
            raise InternetError('internet_disconnected')
        try:
            path = compatibility.plain(self.private / 'state.json')
            deadline = time.monotonic() + 1
            while True:
                try:
                    with path.open('rb') as stream:
                        raw = stream.read(16385)
                    break
                except PermissionError:
                    if time.monotonic() >= deadline:
                        raise StateDelayed('internet_status_invalid') from None
                    time.sleep(.02)
            if len(raw) > 16384:
                raise ValueError()
            value = json.loads(raw.decode('utf-8'))
            if not isinstance(value, dict) or value.get('format') != FORMAT or value.get('nonce') != self.nonce:
                raise ValueError()
            written = value.get('written_monotonic_ns')
            if type(written) is not int or written < 0:
                raise ValueError()
            if not 0 <= time.monotonic_ns() - written <= 10_000_000_000:
                raise StateDelayed('internet_disconnected')
            if value.get('phase') == 'error':
                code = value.get('code')
                if not isinstance(code, str) or not code.startswith('internet_') or len(code) > 64:
                    raise ValueError()
                raise InternetError(code)
            if value.get('phase') != 'ready' or value.get('crossplay',False) is not self.crossplay:
                raise ValueError()
            interface = select_interface(self.room, value['address'], value['device'],
                                         enumerate_interfaces(allow_empty=True, include_all=True))
            peers = value['peers']
            if not isinstance(peers, dict) or len(peers) > 255:
                raise ValueError()
            for address, cost in peers.items():
                if not interface.contains(address) or address == interface.address or cost not in ('p2p', 'relay'):
                    raise ValueError()
                if self.room.mode == 'direct' and cost != 'p2p': raise ValueError()
            if self.handle is not None and not self.alive():
                raise InternetError('internet_disconnected')
            self.address, self.device_name = interface.address, interface.name
            return interface, peers
        except FileNotFoundError:
            if wait_for_initial_state:
                raise
            raise InternetError('internet_disconnected') from None
        except InternetError:
            raise
        except (ValueError, TypeError, KeyError):
            raise InternetError('internet_status_invalid') from None

    def close(self):
        if self.private is None: return
        directory = compatibility.plain(self.private)
        if directory.parent != compatibility.plain(self.root / 'LocalData') or not directory.name.startswith('easytier-uac-'):
            raise InternetError('internet_cleanup_failed')
        (directory / 'stop').touch()
        cleanup_failed = False
        if self.handle:
            api = winapi()
            if api.WaitForSingleObject(self.handle, 45000) != 0:
                raise InternetError('internet_cleanup_failed')
            code = wintypes.DWORD()
            cleanup_failed = not api.GetExitCodeProcess(self.handle, ctypes.byref(code)) or code.value != 0
            api.CloseHandle(self.handle)
            self.handle = None
        shutil.rmtree(directory)
        self.private = None
        if cleanup_failed:
            raise InternetError('internet_cleanup_failed')


def open_overlay(*args, **kwargs):
    if sys.platform == 'linux':
        kwargs.pop('manifest', None)
        from linux_elevation import ElevatedEasyTier as LinuxEasyTier
        return LinuxEasyTier(*args, **kwargs)
    if os.name != 'nt':
        raise InternetError('internet_windows_required')
    # Use the same scoped firewall and parent-lifetime worker even when the
    # invoking console is already elevated; runas adds no second UAC prompt then.
    return ElevatedEasyTier(*args, **kwargs)


class Looks:
    """When the worker asks EasyTier for its peers. Each look starts two programs, so it is every 0.5 s only while
    players connect or leave and for FAST_SECONDS after, then every 3 s for the whole match."""
    FAST, SLOW, FAST_SECONDS = .5, 3., 20.

    def __init__(self, directory):
        self.request = Path(directory) / 'look'
        self.last = self.fast_until = self.peers = None

    def due(self, now, peers):
        asked = self.request.exists()
        if asked:
            try: self.request.unlink()
            except OSError: pass
        if asked or self.fast_until is None or peers != self.peers:
            self.fast_until, self.peers = now + self.FAST_SECONDS, dict(peers)
        if self.last is not None and now - self.last < (self.FAST if now < self.fast_until else self.SLOW):
            return False
        self.last = now
        return True


def worker(request):
    request = compatibility.plain(request)
    directory = compatibility.plain(request.parent)
    if request.name != 'request.json' or request.stat().st_size > 8192:
        raise InternetError('internet_request_invalid')
    value = json.loads(request.read_text(encoding='utf-8'))
    fields={'format', 'root', 'room', 'host', 'parent_pid', 'parent_start', 'nonce'}
    if (not isinstance(value, dict) or set(value) not in (fields, fields|{'crossplay'}) or
            value['format'] != FORMAT or type(value['host']) is not bool or
            type(value.get('crossplay',False)) is not bool or
            type(value['parent_pid']) is not int or type(value['parent_start']) is not int or
            not isinstance(value['nonce'], str) or len(value['nonce']) != 32):
        raise InternetError('internet_request_invalid')
    root = compatibility.plain(value['root'])
    if (directory.parent != compatibility.plain(root / 'LocalData') or not directory.name.startswith('easytier-uac-') or
            Path(__file__).resolve() != root / 'Launcher/easytier_elevation.py'):
        raise InternetError('internet_request_invalid')
    api, parent, stamp, image = parent_process(value['parent_pid'])
    overlay = None
    nonce = value['nonce']
    crossplay = value.get('crossplay',False)
    try:
        # The desktop's backend may run from the app package's identical Python
        # runtime, rather than from the game copy. Bind to the exact process
        # creation and verified interpreter bytes, not merely a reused PID/name.
        if (stamp != value['parent_start'] or image.name.lower() != 'python.exe' or
                compatibility.digest(compatibility.plain(image)) !=
                compatibility.digest(compatibility.plain(root / 'Runtime/python/python.exe'))):
            raise InternetError('internet_parent_invalid')
        from easytier_runtime import EasyTier, refresh_snapshot
        import launch_local
        if crossplay:
            import platform_standalone,crossplay_session
            profile,executable,adapter=platform_standalone.load(root)
            edition=crossplay_session.EXECUTABLE_EDITIONS.get(compatibility.digest(executable))
            if profile['files'][adapter.relative_to(root).as_posix()] not in crossplay_session.ADAPTER_PINS.get(edition,()):
                raise InternetError('internet_runtime_invalid')
        else: launch_local.verify_bundle(root)
        def cancel():
            if (directory / 'stop').exists() or api.WaitForSingleObject(parent, 0) != 0x102:
                raise InternetError('internet_cancelled')
        options=dict(host=value['host'],cancel_check=cancel)
        if crossplay: options['crossplay']=True
        overlay = EasyTier(root, parse(value['room']), **options)
        from windows_system import internet_firewall_level
        early = internet_firewall_level(root) >= 3
        remove_leftovers(root)
        firewall_record(root, nonce).write_bytes(b'crossplay' if crossplay else b'')
        # The rules of easytier-core stand before it starts. Windows asks about a program the moment it listens
        # without a rule for its path, and the core's path is new with every game copy (so after every update).
        if early:
            if crossplay: firewall(root, nonce, crossplay=True, prepare=True)
            else: firewall(root, nonce, prepare=True)
        interface = overlay.start()
        # The crossplay lobby is accepted by the process that asked for this room (the launcher's backend). Its
        # interpreter was verified above to be byte for byte this copy's Python, but it is another file, usually
        # the app package's: the rule for the copy's own python.exe does not cover it.
        if crossplay and early: firewall(root, nonce, interface, crossplay=True, listener=image)
        elif crossplay: firewall(root, nonce, interface, crossplay=True)
        else: firewall(root, nonce, interface)
        request.unlink()  # The private core config is now the only copy on disk.
        deadline = time.monotonic() + 86400
        peers, verified_at = {}, time.monotonic()
        looks = Looks(directory)
        while crossplay or time.monotonic() < deadline:
            cancel()
            if not looks.due(time.monotonic(), peers):
                time.sleep(.25)
                continue
            try:
                interface, peers = refresh_snapshot(overlay, cancel)
                verified_at = time.monotonic()
            except (InternetError, OSError, subprocess.TimeoutExpired) as error:
                if (not crossplay or not passing(error) or overlay.alive() is not True
                        or time.monotonic() - verified_at >= STATE_GRACE):
                    raise
            state=dict(format=FORMAT, nonce=nonce, phase='ready',
                address=interface.address, device=interface.name, peers=peers)
            if crossplay: state['crossplay']=True
            write_state(directory,state)
            try: os.utime(firewall_record(root, nonce))  # in use (remove_leftovers)
            except OSError: pass
            time.sleep(.25)
    except BaseException as error:
        code = getattr(error, 'code', 'internet_failed')
        write_state(directory, dict(format=FORMAT, nonce=nonce, phase='error', code=code))
        return 0 if isinstance(error, InternetError) and code == 'internet_cancelled' else 2
    finally:
        try:
            if overlay:
                try:
                    if crossplay: firewall(root, nonce, crossplay=True)
                    else: firewall(root, nonce)
                    firewall_record(root, nonce).unlink(missing_ok=True)
                finally:
                    overlay.close()
        finally:
            try:
                request.unlink(missing_ok=True)
                # A terminated normal launcher cannot reap its IPC directory.
                # Leave a live parent its final state; reap it ourselves only
                # after the exact parent handle is signalled.
                if api.WaitForSingleObject(parent,0) == 0:
                    shutil.rmtree(compatibility.plain(directory))
            finally:
                api.CloseHandle(parent)
    return 0


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--request', type=Path, required=True)
    try:
        result = worker(parser.parse_args().request)
    except BaseException:
        # The parent receives fixed state categories; never emit request secrets.
        sys.exit(2)
    sys.exit(result)
