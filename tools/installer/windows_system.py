"""Fixed Windows API helper operations. No shell, PowerShell or policy changes."""
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import subprocess
import sys

import compatibility

SYSTEM_FILES=('WePlay.WindowsHelper.exe','WePlay.WindowsHelper.dll',
              'WePlay.WindowsHelper.deps.json','WePlay.WindowsHelper.runtimeconfig.json')

def helper_directory(root=None):
    if root is None:
        module=Path(__file__).resolve()
        root=module.parents[2] if module.parent.name=='installer' else module.parent.parent
    return compatibility.plain(Path(root)/'Runtime/dotnet')

def command(action,*arguments,root=None,timeout=30):
    if action not in ('interfaces','processes','lan-firewall','internet-firewall','inspect-firewall','adapter-cleanup','capabilities',
                      'firewall-sweep'):
        raise ValueError('helper_invalid')
    executable=compatibility.plain(helper_directory(root)/'WePlay.WindowsHelper.exe')
    environment={key:value for key,value in os.environ.items()
                 if not key.upper().startswith(('DOTNET_','CORECLR_','COR_','COMPLUS_'))}
    environment['PATH']=str(Path(os.environ.get('SystemRoot',r'C:\Windows'))/'System32')
    result=subprocess.run([str(executable),action,*map(str,arguments)],capture_output=True,
        timeout=timeout,env=environment,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    if result.returncode or len(result.stdout)>1024*1024:
        raise ValueError('helper_failed')
    return result.stdout

def process_names():
    """Read process names directly before installation, without loading an installed helper."""
    if os.name == 'posix':
        names = []
        for process in Path('/proc').iterdir():
            if process.name.isdecimal():
                try:
                    names.append((process / 'comm').read_text().strip().casefold())
                except (FileNotFoundError, ProcessLookupError, PermissionError):
                    continue
        return names
    if os.name!='nt':raise ValueError('Process inspection requires Windows')
    class Entry(ctypes.Structure):
        _fields_=[('size',wintypes.DWORD),('usage',wintypes.DWORD),('pid',wintypes.DWORD),
            ('heap',ctypes.c_size_t),('module',wintypes.DWORD),('threads',wintypes.DWORD),
            ('parent',wintypes.DWORD),('priority',wintypes.LONG),('flags',wintypes.DWORD),
            ('name',wintypes.WCHAR*260)]
    api=ctypes.WinDLL('kernel32',use_last_error=True)
    api.CreateToolhelp32Snapshot.argtypes=[wintypes.DWORD,wintypes.DWORD];api.CreateToolhelp32Snapshot.restype=wintypes.HANDLE
    api.Process32FirstW.argtypes=[wintypes.HANDLE,ctypes.POINTER(Entry)];api.Process32FirstW.restype=wintypes.BOOL
    api.Process32NextW.argtypes=[wintypes.HANDLE,ctypes.POINTER(Entry)];api.Process32NextW.restype=wintypes.BOOL
    api.CloseHandle.argtypes=[wintypes.HANDLE];api.CloseHandle.restype=wintypes.BOOL
    handle=api.CreateToolhelp32Snapshot(2,0)
    if handle in (None,ctypes.c_void_p(-1).value):raise ValueError('Process inspection failed')
    try:
        entry=Entry();entry.size=ctypes.sizeof(entry);found=[]
        present=api.Process32FirstW(handle,ctypes.byref(entry))
        if not present:raise ValueError('Process inspection failed')
        while present:
            found.append(entry.name.casefold())
            if len(found)>32768:raise ValueError('Process inspection overflow')
            present=api.Process32NextW(handle,ctypes.byref(entry))
        if ctypes.get_last_error()!=18:raise ValueError('Process inspection failed')
        return found
    finally:api.CloseHandle(handle)

def process_paths():
    rows=json.loads(command('processes').decode('utf-8-sig'))
    if not isinstance(rows,list) or len(rows)>4096:raise ValueError('managed_copy_busy')
    paths=[]
    for row in rows:
        if not isinstance(row,dict) or set(row)!={'pid','name','path','s7_service'}:
            raise ValueError('managed_copy_busy')
        path=row['path']
        if not isinstance(path,str) or not Path(path).is_absolute():raise ValueError('managed_copy_busy')
        paths.append(path)
    return paths

def lan_firewall(root,*,remove=False,listener=None):
    """The standing firewall rules of one game copy (every network profile, local subnet): apply or remove.

    listener is the launcher's own Python (launcher_python): it searches the LAN and accepts LAN lobbies in its own
    process, so it needs a rule like the copy's programs. Only a helper with network_rules 3 knows it."""
    root=compatibility.plain(root)
    extra=('listener',compatibility.plain(listener)) if listener is not None and not remove else ()
    return command('lan-firewall',root,'remove' if remove else 'apply',*extra,timeout=180)

def launcher_python(root):
    """This process' interpreter when it is the app package's copy of the game copy's Python, else None.

    The helper opens the firewall for no other program: same bytes as the copy's interpreter, name python.exe."""
    try:
        own=compatibility.plain(Path(sys.executable));copy=compatibility.plain(Path(root)/'Runtime/python/python.exe')
        if own.name.casefold()!='python.exe' or os.path.normcase(str(own))==os.path.normcase(str(copy)):return None
        return own if compatibility.digest(own)==compatibility.digest(copy) else None
    except (OSError,ValueError):
        return None

def capability(root,name):
    """One number of the helper's capabilities (0 when the helper is older, missing or does not answer)."""
    try:
        value=json.loads(command('capabilities',root=root,timeout=15))
        level=value.get(name) if isinstance(value,dict) and value.get('format')=='weplay-windows-capabilities-v1' else None
        return level if type(level) is int else 0
    except (OSError,ValueError,subprocess.TimeoutExpired):
        return 0

def internet_firewall_level(root):
    """What the helper of this copy can do for a room: 3 knows `prepare` and the listener rule, 2 does not.

    A copy whose helper is older than its launcher tools keeps working the old way (its rules come after the core
    started, so Windows may ask once); nothing fails because of the difference."""
    return capability(root,'internet_firewall')

def elevated():
    """This process has administrator rights: the helper can change rules without a Windows prompt."""
    return os.name=='nt' and bool(ctypes.windll.shell32.IsUserAnAdmin())

def firewall_sweep(root=None):
    """Remove this project's own firewall rules whose program file is gone (game copies that were replaced)."""
    return command('firewall-sweep',root=root,timeout=60)

def internet_firewall(root,key,interface=None,*,crossplay=False,prepare=False,listener=None):
    """The scoped firewall rules of one room: prepare (before easytier-core starts), apply (overlay is up), remove.

    prepare installs only the two rules of easytier-core. They need neither the overlay address nor the adapter,
    and they have to stand before the core listens: Windows asks about a program the moment it listens without a
    rule for it. listener is the program that accepts the crossplay lobby (the launcher's backend Python when it
    is not the game copy's own); the helper admits it only when it is byte for byte this copy's interpreter."""
    if type(crossplay) is not bool or type(prepare) is not bool: raise ValueError('helper_invalid')
    if prepare:
        if interface is not None or listener is not None: raise ValueError('helper_invalid')
        args=(root,key,'prepare')
    elif interface is None:
        if listener is not None: raise ValueError('helper_invalid')
        args=(root,key,'remove')
    else:
        args=(root,key,'apply',interface.address,interface.name)
        if listener is not None:
            if not crossplay: raise ValueError('helper_invalid')
            args += ('listener',str(compatibility.plain(listener)))
    if crossplay: args += ('crossplay',)
    return command('internet-firewall',*args,root=root)

def remove_adapter(root,name,address,*,crossplay=False):
    if type(crossplay) is not bool:raise ValueError('helper_invalid')
    args=(root,name,address,'crossplay') if crossplay else (root,name,address)
    return command('adapter-cleanup',*args,root=root)


def prime_windows_root(host,port=443,*,timeout=10):
    """Let CryptoAPI build the chain of the server certificate once.

    A freshly installed Windows downloads most trusted roots only on first
    use through Automatic Root Update. Python's OpenSSL reads the existing
    ROOT store and never triggers that download, so the first HTTPS request
    fails with CERTIFICATE_VERIFY_FAILED (Sandbox 2026-12-05). The
    certificate fetched here is never trusted by us: it only triggers the
    Windows root download; the retry still verifies normally.
    """
    if os.name!='nt':raise ValueError('Root update requires Windows')
    import ssl
    der=ssl.PEM_cert_to_DER_cert(ssl.get_server_certificate((host,port),timeout=timeout))
    class EnhancedKeyUsage(ctypes.Structure):
        _fields_=[('count',wintypes.DWORD),('identifiers',ctypes.c_void_p)]
    class UsageMatch(ctypes.Structure):
        _fields_=[('type',wintypes.DWORD),('usage',EnhancedKeyUsage)]
    class ChainParameters(ctypes.Structure):
        _fields_=[('size',wintypes.DWORD),('requested',UsageMatch)]
    api=ctypes.WinDLL('crypt32',use_last_error=True)
    api.CertCreateCertificateContext.argtypes=[wintypes.DWORD,ctypes.c_char_p,wintypes.DWORD]
    api.CertCreateCertificateContext.restype=ctypes.c_void_p
    api.CertGetCertificateChain.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,ctypes.c_void_p,
        ctypes.POINTER(ChainParameters),wintypes.DWORD,ctypes.c_void_p,ctypes.POINTER(ctypes.c_void_p)]
    api.CertGetCertificateChain.restype=wintypes.BOOL
    api.CertFreeCertificateChain.argtypes=[ctypes.c_void_p];api.CertFreeCertificateChain.restype=None
    api.CertFreeCertificateContext.argtypes=[ctypes.c_void_p];api.CertFreeCertificateContext.restype=wintypes.BOOL
    certificate=api.CertCreateCertificateContext(0x10001,der,len(der))
    if not certificate:raise OSError(ctypes.get_last_error(),'certificate context failed')
    try:
        parameters=ChainParameters();parameters.size=ctypes.sizeof(parameters)
        chain=ctypes.c_void_p()
        if not api.CertGetCertificateChain(None,certificate,None,None,ctypes.byref(parameters),0,None,ctypes.byref(chain)):
            raise OSError(ctypes.get_last_error(),'certificate chain failed')
        api.CertFreeCertificateChain(chain)
    finally:api.CertFreeCertificateContext(certificate)


def _trusted_https_connection():
    import http.client,ssl

    class TrustedHTTPSConnection(http.client.HTTPSConnection):
        """HTTPS with full verification that lets Windows fetch a missing root once."""
        def connect(self):
            try:
                return super().connect()
            except ssl.SSLCertVerificationError:
                if os.name!='nt':raise
                self.close()
                try:prime_windows_root(self.host,self.port,timeout=self.timeout if isinstance(self.timeout,(int,float)) else 10)
                except (OSError,ValueError):pass
                # A new default context reloads the Windows ROOT/CA stores.
                self._context=ssl.create_default_context()
                return super().connect()
    return TrustedHTTPSConnection


TrustedHTTPSConnection=_trusted_https_connection()
