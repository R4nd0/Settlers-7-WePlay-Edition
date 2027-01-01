"""Bounded desktop IPC over stdin/stdout; one managed application per command.

No free-form command execution or endpoint entry. The GUI supplies selections;
the existing installer, profile journal, launch locks and LAN checks do the work.
"""
import argparse
from contextlib import ExitStack, contextmanager, nullcontext, redirect_stdout
import errno
from functools import wraps
import hashlib
import http.client
import io
import json
import msvcrt
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
import uuid

sys.path[:0]=[str(Path(__file__).resolve().parent),str(Path(__file__).resolve().parent.parent/'offline-ui'),
              str(Path(__file__).resolve().parent.parent/'d3d11')]
import compatibility as content
import verified_copy
# Unchanged files are not re-read before every start (owner decision 2026-12-07).
verified_copy.install()
import display_settings as display
import game_detection
import graphics_choice as choice
import graphics_profile as graphics
import install
import launch_local
import launch_auto_lan
import player_settings
import quality_settings as quality
import desktop_settings
from lan_discovery import LanDiscovery
from lan_hub import LanHubError
from lan_interfaces import enumerate_interfaces
from lobby_directory import DISCOVERY_PORT, json_record, encode, validate_discovery_port
from lobby_picker import read_choice
from standalone_entry import NativeStartupError
from update_join_menu import GameRunningError

FORMAT='s7-desktop-install-v1'
INSTALL_FORMAT='s7-desktop-install-v2'
REMASTER_DISK=100*1024*1024  # free space for the generated data (15 MB) and what Windows needs beside it
REQUEST='s7-desktop-request-v1'
HEX=re.compile('[0-9a-f]{32}')
GAME_LOG_NAME=re.compile(r'(?:THE SETTLERS 7 - History Edition|Profiles)_AGame_\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2}\.log',re.ASCII)
LOAD_COUNTER=re.compile(rb'Loading screen counter: ([0-9]{1,6}) of total ([0-9]{1,6})')


def last_game_load(root, *, gold):
    profile='Profiles' if gold else 'THE SETTLERS 7 - History Edition'
    folder=graphics._plain(root/'LocalData/ProfileRoot'/profile/'Logfiles')
    if not folder.is_dir():
        return None
    names=(item.name for item in folder.iterdir()
           if item.name.startswith(profile+'_') and GAME_LOG_NAME.fullmatch(item.name))
    latest=max(names,default=None)
    if latest is None:
        return None
    limit=256*1024
    with graphics._plain(folder/latest).open('rb') as stream:
        truncated=stream.seek(0,os.SEEK_END)>limit
        stream.seek(-limit if truncated else 0,os.SEEK_END if truncated else os.SEEK_SET)
        lines=stream.read(limit).split(b'\n')
    result={'phase':'unknown' if truncated else 'no_match_load','tail_truncated':truncated}
    in_match=False
    for line in lines[int(truncated):-1]:
        line=line.rstrip(b'\r')
        if line.startswith(b'Loading map: '):
            path=line[len(b'Loading map: '):].lower().replace(b'\\',b'/')
            in_match=path.startswith((b'maps/',b'wipmaps/')) and not path.startswith(b'maps/menu/')
            if in_match:
                result={'phase':'map_loading','tail_truncated':truncated}
        elif in_match and line==b'OnFirstFrame' and result['phase']=='map_loading':
            result['phase']='first_frame'
        elif in_match and (counter:=LOAD_COUNTER.fullmatch(line)):
            result.update(phase='loading_counter',counter=int(counter[1]),total=int(counter[2]))
    return result


SUPPORT_BUNDLE='support-bundle.zip'
SUPPORT_MAX_AGE=7*24*3600
SUPPORT_BUDGET=9*1024*1024  # stays below Discord's 10 MB attachment limit
# (folder, accepted name, newest count, per-file byte limit), in priority order.
SUPPORT_SOURCES=(
    ('Logfiles',GAME_LOG_NAME,8,512*1024),
    ('Minidumps',re.compile(r'[^\\/]{1,120}\.dmp',re.ASCII|re.IGNORECASE),3,4*1024*1024),
    ('Savegames',re.compile(r'DESYNCSAVE\.s7s',re.ASCII|re.IGNORECASE),1,8*1024*1024),
    ('Replays',re.compile(r'[^\\/]{1,120}\.rpl',re.ASCII|re.IGNORECASE),4,2*1024*1024),
)
USER_PATH=re.compile(r'([A-Za-z]:[\\/](?:Users|Dokumente und Einstellungen|Documents and Settings)[\\/])[^\\/\r\n"<>|:*?]+',re.IGNORECASE)


def redact_log(data):
    """Remove the Windows account and computer names from a game log."""
    text=data.decode('latin-1')
    text=USER_PATH.sub(lambda match:match[1]+'<user>',text)
    names=((os.environ.get('USERNAME',''),'<user>'),(os.environ.get('COMPUTERNAME',''),'<pc>'))
    # Longer names first, so a user name inside the computer name stays whole.
    for name,marker in sorted(names,key=lambda item:-len(item[0])):
        if len(name)>=3:
            text=re.sub(r'(?<![0-9A-Za-z])'+re.escape(name)+r'(?![0-9A-Za-z])',marker,text,flags=re.IGNORECASE)
    return text.encode('latin-1')


def collect_support_files(profile, *, now=None, budget=SUPPORT_BUDGET):
    """Choose recent game logs, crash dumps, the desync save and replays.

    Returns (entries, skipped): entries are (archive name, bytes, mtime) in
    priority order whose compressed size fits the budget.
    """
    import zlib
    now=time.time() if now is None else now
    entries,skipped,used=[],[],0
    for folder,pattern,count,limit in SUPPORT_SOURCES:
        try:
            directory=graphics._plain(profile/folder)
            if not directory.is_dir():continue
            candidates=[]
            for item in directory.iterdir():
                if not pattern.fullmatch(item.name):continue
                info=item.lstat()
                if not stat.S_ISREG(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:continue
                if now-info.st_mtime>SUPPORT_MAX_AGE:continue
                candidates.append((info.st_mtime,item.name,info.st_size))
        except OSError:
            skipped.append({'folder':folder,'reason':'unreadable'});continue
        for mtime,name,size in sorted(candidates,reverse=True)[:count]:
            try:
                with graphics._plain(directory/name).open('rb') as stream:
                    if size>limit:
                        if folder!='Logfiles':
                            skipped.append({'file':folder+'/'+name,'reason':'too_large'});continue
                        stream.seek(-limit,os.SEEK_END)
                    data=stream.read(limit)
            except OSError:
                skipped.append({'file':folder+'/'+name,'reason':'unreadable'});continue
            if folder=='Logfiles':data=redact_log(data)
            packed=len(zlib.compress(data,6))+256
            if used+packed>budget:
                skipped.append({'file':folder+'/'+name,'reason':'size_budget'});continue
            used+=packed
            entries.append((folder+'/'+name,data,mtime))
    return entries,skipped


ONLINE_LOGS=('weplay-online.jsonl','weplay-online.1.jsonl')
ONLINE_LOG_LIMIT=256*1024
NATIVE_STATUS='native-status.txt'
NATIVE_LINE=re.compile(r'[a-z0-9][a-z0-9-]{0,95}')
CHOICE_FLAGS=('simple_menu','anisotropic_filtering','extended_detail','link_shadow_range','detailed_shadows',
              'extended_shadow_range','midsummer_tone','enhanced_aa','contact_shadows','ultra_shadows','maximum_fx')
INI_SECTIONS=('quality','effects','display')
INI_KEY=re.compile(r'[A-Za-z][A-Za-z0-9]{0,39}')


def _small_file(path, limit):
    """The last `limit` bytes of a regular file, or None."""
    try:
        info=path.lstat()
        if not stat.S_ISREG(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:return None
        with path.open('rb') as stream:
            if info.st_size>limit:stream.seek(-limit,os.SEEK_END)
            return stream.read(limit),info.st_mtime
    except OSError:
        return None


def _online_rows(data):
    """weplay-online.jsonl again through the online log's own filter: states, codes, slots and counts only."""
    from crossplay_late_join import LOG_FIELDS,LOG_TEXT
    rows=[]
    for line in data.decode('utf-8','replace').splitlines():
        try:value=json.loads(line)
        except ValueError:continue
        if not isinstance(value,dict) or not isinstance(value.get('kind'),str) or not LOG_TEXT.fullmatch(value['kind']):continue
        row={'kind':value['kind']}
        if isinstance(value.get('time'),str) and re.fullmatch(r'[0-9T:.+-]{10,40}',value['time']):row={'time':value['time'],**row}
        for key in LOG_FIELDS:
            item=value.get(key)
            if type(item) is int or (isinstance(item,str) and LOG_TEXT.fullmatch(item)):row[key]=item
        rows.append(json.dumps(row,separators=(',',':')))
    return ('\n'.join(rows)+'\n').encode('utf-8') if rows else b''


def _options_values(data):
    """Numeric [Quality]/[Effects]/[Display] values of the game's Options.ini (what the game really ran with)."""
    result,section={},None
    for line in data.decode('utf-8','replace').splitlines():
        line=line.strip()
        if line.startswith('[') and line.endswith(']'):
            section=line[1:-1].strip().casefold();continue
        key,sep,value=line.partition('=')
        key,value=key.strip(),value.strip()
        if sep and section in INI_SECTIONS and INI_KEY.fullmatch(key) and re.fullmatch(r'-?[0-9]{1,6}',value):
            result.setdefault(section,{})[key]=int(value)
    return result


def graphics_summary(root, profile):
    """Graphics facts of one copy for comparing players: levels, effects, detail options, display mode and size.

    No GPU name, path or account data (the diagnostics report lists the graphics devices separately)."""
    summary={'format':'s7-graphics-summary-v1'}
    found=False
    raw=_small_file(graphics._plain(root/'LocalData/graphics-choice.json'),64*1024)
    if raw:
        try:choice=json.loads(raw[0])
        except ValueError:choice=None
        if isinstance(choice,dict):
            found=True
            picked={name:choice[name] for name in CHOICE_FLAGS if type(choice.get(name)) is bool}
            if type(choice.get('detail_level')) is int and 0<=choice['detail_level']<=9:picked['detail_level']=choice['detail_level']
            picked['gpu_selected']=choice.get('choice') is not None
            screen=choice.get('display')
            if isinstance(screen,dict):
                picked['display']={name:screen[name] for name in ('width','height') if type(screen.get(name)) is int and 0<screen[name]<100000}
                if screen.get('mode') in ('windowed','borderless','fullscreen'):picked['display']['mode']=screen['mode']
            for group in ('native_graphics','on12'):
                if isinstance(choice.get(group),dict):
                    picked[group]={name:value for name,value in choice[group].items()
                                   if isinstance(name,str) and INI_KEY.fullmatch(name.replace('_','')) and
                                   (type(value) in (bool,int) or (isinstance(value,str) and re.fullmatch(r'[a-z0-9_]{1,24}',value)))}
            summary['choice']=picked
    raw=_small_file(graphics._plain(root/'LocalData/graphics-quality.json'),4096)
    if raw:
        try:quality=json.loads(raw[0])
        except ValueError:quality=None
        if isinstance(quality,dict):
            found=True
            summary['quality']={name:value for name,value in quality.items() if INI_KEY.fullmatch(str(name)) and type(value) is int}
    if profile is not None:
        raw=_small_file(graphics._plain(profile/'Options.ini'),64*1024)
        if raw:
            found=True
            summary['options_ini']=_options_values(raw[0])
    return summary if found else None


def collect_local_diagnostics(root, profile):
    """WePlay's own diagnostics of the copy for the support package (rc4.18-dev.21): the online log, the native
    status markers and a graphics summary. Only codes, counts and numbers; entries are (name, bytes, mtime)."""
    entries=[]
    data=graphics._plain(root/'LocalData')
    for name in ONLINE_LOGS:
        raw=_small_file(data/name,ONLINE_LOG_LIMIT)
        if raw:
            text=_online_rows(raw[0])
            if text:entries.append(('weplay/'+name,text,raw[1]))
    raw=_small_file(data/NATIVE_STATUS,64*1024)
    if raw:
        lines=[line.strip() for line in raw[0].decode('ascii','replace').splitlines()]
        lines=[line for line in lines if NATIVE_LINE.fullmatch(line)]
        if lines:entries.append(('weplay/'+NATIVE_STATUS,('\n'.join(lines)+'\n').encode('ascii'),raw[1]))
    raw=_small_file(data/'On12/last-start.json',16*1024)
    if raw:
        # Which FSR version and frame generation ran, and why no better one (docs/ON12-ALL-GPUS.md).
        try:last=json.loads(raw[0])
        except ValueError:last=None
        if isinstance(last,dict) and last.get('format')=='s7-on12-last-start-v1':
            entries.append(('weplay/on12-last-start.json',json.dumps(last,indent=2,sort_keys=True).encode('utf-8'),raw[1]))
    summary=graphics_summary(root,profile)
    if summary is not None:
        entries.append(('weplay/graphics-summary.json',json.dumps(summary,indent=2,sort_keys=True).encode('utf-8'),time.time()))
    return entries


CRASH_LINE=re.compile(rb'ERROR: Exception (0x[0-9a-fA-F]{8}) at (0x[0-9a-fA-F]{8})')
CRASH_ACCESS=re.compile(rb'(Read from|Write to|Execute at) location (0x[0-9a-fA-F]{8})')
CRASH_MODULE=re.compile(rb'in\s+module ([A-Za-z0-9_.\-]{1,64}\.(?:exe|dll|vPlugin))',re.IGNORECASE)
CRASH_FRAME=re.compile(rb'^\s*0023:([0-9a-fA-F]{8}) +0x[0-9A-F]{8} 0x[0-9A-F]{8} 0x[0-9A-F]{8} 0x[0-9A-F]{8}\s+([A-Za-z0-9_.\-]{1,64}\+[0-9]{1,10})')
MAP_LINE=re.compile(rb'Loading map: ([^\r\n]{1,200}?)(?: using template|\r?$)',re.MULTILINE)
PLAYER_LINE=re.compile(rb'\]Player ([0-9]{1,2}) initialized in state engine!')
LOG_STAMP=re.compile(r'_AGame_(\d{4}-\d{2}-\d{2})_(\d{2})-(\d{2})-(\d{2})\.log$')


def game_session(data, name):
    """Summarise one game log without paths or names: map, players, end, crash."""
    stamp=LOG_STAMP.search(name)
    result={'started_local':f'{stamp[1]}T{stamp[2]}:{stamp[3]}:{stamp[4]}' if stamp else None,
            'map':None,'players':0,'reached_first_frame':b'OnFirstFrame' in data,'end':'unknown'}
    maps=MAP_LINE.findall(data)
    for raw in reversed(maps):
        value=raw.decode('latin-1').replace('\\','/').rsplit('/',1)[-1]
        if re.fullmatch(r'[A-Za-z0-9_\-]{1,80}(?: \([A-Za-z0-9 ]{1,40}\))?',value) and not raw.lower().startswith(b'maps\\menu'):
            result['map']=value;break
    result['players']=len(set(PLAYER_LINE.findall(data)))
    crash=CRASH_LINE.search(data)
    if crash:
        tail=data[crash.start():crash.start()+16384]
        access=CRASH_ACCESS.search(tail);module=CRASH_MODULE.search(tail)
        frames=[]
        for line in tail.split(b'\n'):
            frame=CRASH_FRAME.match(line)
            if frame and len(frames)<12:frames.append(frame[2].decode('ascii'))
        result['end']='crash'
        result['exception']={'code':crash[1].decode().lower(),'address':crash[2].decode().lower(),
            'module':module[1].decode('ascii') if module else None,
            'access':{b'Read from':'read',b'Write to':'write',b'Execute at':'execute'}[access[1]] if access else None,
            'target':access[2].decode().lower() if access else None,'frames':frames}
    elif b'ShutDown Network Engine' in data or b'Total amount of leaked memory' in data:
        result['end']='clean'
    result['network_disconnect']=b'Disconnected from' in data
    return result


def recent_game_issues(profile, *, now=None, limit=6):
    """Recent sessions from game logs plus desync saves and crash dumps."""
    now=time.time() if now is None else now
    report={'sessions':[],'desync_save_utc':None,'crash_dumps_7d':0,'newest_crash_dump_utc':None}
    folder=profile/'Logfiles'
    if folder.is_dir():
        logs=[]
        for item in folder.iterdir():
            if GAME_LOG_NAME.fullmatch(item.name):
                info=item.lstat()
                if stat.S_ISREG(info.st_mode) and now-info.st_mtime<=SUPPORT_MAX_AGE:logs.append((info.st_mtime,item.name))
        for _,name in sorted(logs,reverse=True)[:limit]:
            with graphics._plain(folder/name).open('rb') as stream:
                data=stream.read(2*1024*1024)
            report['sessions'].append(game_session(data,name))
    desync=profile/'Savegames/DESYNCSAVE.s7s'
    if desync.is_file() and now-desync.stat().st_mtime<=SUPPORT_MAX_AGE:
        report['desync_save_utc']=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime(desync.stat().st_mtime))
    dumps=profile/'Minidumps'
    if dumps.is_dir():
        times=[item.stat().st_mtime for item in dumps.iterdir() if item.suffix.lower()=='.dmp' and item.is_file()]
        times=[value for value in times if now-value<=SUPPORT_MAX_AGE]
        report['crash_dumps_7d']=len(times)
        if times:report['newest_crash_dump_utc']=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime(max(times)))
    return report


def _run_quiet(command,timeout):
    return subprocess.run(command,capture_output=True,timeout=timeout,
                          creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))


def system_tool(name):
    """A Windows tool by its full path: the launcher runs as administrator and must not search the PATH for it."""
    return str(Path(os.environ.get('SystemRoot') or r'C:\Windows')/'System32'/name)


def security_products():
    """Antivirus and firewall products registered in Windows Security Center."""
    script=("$ErrorActionPreference='Stop';foreach($c in 'AntiVirusProduct','FirewallProduct'){"
            "Get-CimInstance -Namespace root/SecurityCenter2 -ClassName $c | ForEach-Object {"
            "$c+'|'+$_.displayName+'|'+$_.productState}}")
    result=_run_quiet([system_tool('WindowsPowerShell/v1.0/powershell.exe'),'-NoProfile','-NonInteractive','-Command',script],20)
    if result.returncode:return None
    products=[]
    for line in result.stdout.decode('utf-8','replace').splitlines()[:16]:
        parts=line.strip().split('|')
        if len(parts)!=3 or not parts[2].isdigit():continue
        name=re.sub(r'[^\w .()+\-]','',parts[1],flags=re.ASCII)[:64].strip()
        if not name:continue
        state=int(parts[2])
        products.append({'kind':'antivirus' if parts[0]=='AntiVirusProduct' else 'firewall','name':name,
                         'enabled':(state>>12)&0xf==1})
    return products


def filter_service():
    """State of the Windows Base Filtering Engine that network isolation needs."""
    result=_run_quiet([system_tool('sc.exe'),'query','BFE'],10)
    text=result.stdout.decode('latin-1','replace')
    for state in ('RUNNING','STOPPED','START_PENDING','STOP_PENDING','PAUSED'):
        if re.search(r':\s*\d+\s+'+state,text):return state.lower()
    return 'unknown'


def install_location(root):
    """Where the game copy lives, as categories only (never the path)."""
    import ctypes
    import platform_standalone
    path=os.path.abspath(root)
    def inside(base):
        return bool(base) and os.path.normcase(path+os.sep).startswith(os.path.normcase(os.path.abspath(base)+os.sep))
    drive=os.path.splitdrive(path)[0]+'\\'
    kinds={2:'removable',3:'fixed',4:'network',5:'optical',6:'ramdisk'}
    return {'linked_folder':platform_standalone.reparse_ancestor(Path(path)/'Base'),
            'onedrive':any(inside(os.environ.get(name)) for name in ('OneDrive','OneDriveConsumer','OneDriveCommercial')),
            'user_profile':inside(os.environ.get('USERPROFILE')),
            'drive_type':kinds.get(ctypes.windll.kernel32.GetDriveTypeW(drive),'unknown')}


def isolation_check(root):
    import platform_standalone
    if not platform_standalone.enabled(root):return {'status':'not_used'}
    _,executable,_=platform_standalone.load(root)
    result=_run_quiet([str(root/platform_standalone.POLICY_FILE),'check',str(executable)],30)
    status='ok' if not result.returncode else 'needs_admin' if result.returncode==5 else 'failed'
    return {'status':status,'windows_code':platform_standalone.policy_result(result.stderr)}


class Cancelled(RuntimeError): pass


# What DXVK keeps of the shaders it built. It names its version inside and rejects a file of another one.
SHADER_CACHE=re.compile(r'.+(\.dxvk-cache|\.dxvk\.(bin|lut))',re.I)
PROFILE_REPORTS=('.log','.dmp','.mdmp','.tmp')


class ProfileFileError(ValueError):
    """A save or setting that cannot be copied into the new game copy; the player reads which one."""
    def __init__(self,name):
        super().__init__(Path(name).as_posix())


def disk_full(error):
    """Whether this error, or one it came from, says that the drive is full."""
    seen=set()
    while error is not None and id(error) not in seen:
        seen.add(id(error))
        if isinstance(error,OSError):
            if error.errno==errno.ENOSPC or getattr(error,'winerror',None) in (39,112):return True
            # shutil.copytree collects (source, target, text) of every file that failed.
            rows=error.args[0] if isinstance(error,shutil.Error) and error.args and isinstance(error.args[0],list) else []
            if any(re.search(r'\[(?:Errno 28|WinError (?:39|112))\]',str(row[-1])) for row in rows if row):return True
        error=error.__cause__ or error.__context__
    return False


def verified_operation(method):
    @wraps(method)
    def invoke(self,*args,**kwargs):
        with self.verification():return method(self,*args,**kwargs)
    return invoke


class Console(io.TextIOBase):
    def __init__(self, emit):self.emit=emit;self.pending=''
    def write(self,text):
        self.pending+=text
        while '\n' in self.pending:
            line,self.pending=self.pending.split('\n',1)
            if line.strip():self.emit('log',text=line[:512])
        self.pending=self.pending[-2048:]
        return len(text)
    def flush(self):pass


class OwnCoordinators:
    """LAN discovery limited to this PC's own coordinators: what other PCs run cannot stop a normal S7 start."""
    def __init__(self,directory,interfaces):
        self.directory=directory;self.own={interface.address for interface in interfaces}
    def list_rooms(self,*,timeout=1):
        return [room for room in self.directory.list_rooms(timeout=timeout) if room.endpoint.host in self.own]


def own_lan_hub(name):
    """launch_auto_lan picker: the S7 start's local session service is this PC's own coordinator, never another PC's.

    The launcher used to join the first coordinator it found on the LAN. Two WePlay PCs in one network then ran one
    game's sessions on the other PC: its WePlay Online lobby (whose platform services are local to each member) still
    created its native session there, and when that service failed the game crashed in its own session-create code
    (rc4.18-dev.15, 2026-12-20). WePlay lobbies, LAN and Public, have their own services and need no shared one.
    enumerate_interfaces() already refused a PC without a private LAN; the first interface is the one the automatic
    start tried first. The coordinator is private: it answers this PC only, so a LAN start elsewhere never joins it.
    The LAN start (`lan-shared-play`) passes no picker and shares one coordinator with the other PCs.
    """
    name=player_settings.player_name(name)
    def pick(root,directory,interfaces,expected):
        return {'action':'create','network':0,'display_name':name,'private':True}
    return pick

# Folder beside the copies with the player's own files that a repair did not take over.
LEFT_OUT='Left out of the WePlay copy'


class Desktop:
    def __init__(self, app, emit=lambda *a,**k:None, operation=None):
        self.app=graphics._plain(app)
        self.package=graphics._plain(self.app/'Package')
        self.state=graphics._plain(self.app/'State');self.state.mkdir(exist_ok=True)
        self.owner=hashlib.sha256(str(self.app).casefold().encode('utf-8')).hexdigest()
        self.emit=emit
        self.operation=operation or uuid.uuid4().hex
        if not HEX.fullmatch(self.operation):raise ValueError('request_invalid')
        self.cancel=graphics._plain(self.state/('cancel-'+self.operation))
        self.last_progress=0.0
        self.finalizing=False
        self.without_remaster=False
        self._verification=None
        self._settings_lock_held=False

    @contextmanager
    def verification(self):
        previous=self._verification
        if previous is None:self._verification=install.VerifiedPackage(self.package)
        try:yield
        finally:self._verification=previous

    def package_manifest(self):
        value=self._verification.load() if self._verification is not None else install.package_manifest(self.package)
        import release_policy
        release_policy.check_package(self.app,value)
        return value

    def is_gold(self,root=None):
        import gold_support
        return gold_support.is_gold(self.game() if root is None else root)

    def verify_progress(self,current,total):
        self.progress('verify',current,total)

    def verify_record(self,root):
        """Per-copy record of files proven unchanged; kept outside the copy."""
        name=hashlib.sha256(str(graphics._plain(root)).casefold().encode('utf-8')).hexdigest()[:32]
        record=self.state/'VerifiedCopies'/(name+'.json')
        verified_copy.register(root,record)
        return record

    def verify_instance(self,root,full=False):
        import platform_standalone
        if (Path(root)/platform_standalone.RECORD).is_file():
            platform_standalone.require_helper(Path(root)/platform_standalone.POLICY_FILE)
        if self.is_gold(root):
            import gold_support
            value=verified_copy.gold_verify(gold_support,self.package,root,record=self.verify_record(root),full=full,progress=self.verify_progress)
        else:value=verified_copy.verify(root,progress=self.verify_progress,full=full,record=self.verify_record(root))
        if self.package_manifest().get('platform_independent',False):
            platform_standalone.load(root)
        return value

    def operation_state(self,phase):self.emit('operation_state',phase=phase)

    def progress(self,phase,current=0,total=0):
        if not self.finalizing and self.cancel.exists():raise Cancelled('cancelled')
        if phase=='patch':self.finalizing=True;self.operation_state('critical')
        now=time.monotonic()
        if phase!='copy' or now-self.last_progress>=.2 or current==total:
            self.emit('progress',phase=phase,current=current,total=total)
            self.last_progress=now

    def read(self,path,default=None,limit=4*1024*1024):
        path=graphics._plain(path)
        return graphics._json(graphics._read(path,limit)) if path.exists() else default

    def write(self,path,value):
        path=graphics._plain(path)
        graphics.atomic_write(path,graphics.encoded(value),graphics._plain(path.parent))

    def installed(self):
        try:value=self.read(self.state/'installation.json')
        except (OSError,ValueError):raise ValueError('installation_invalid') from None
        if value is None:return None
        return self.validate_installation(value)

    def validate_installation(self,value):
        if not isinstance(value,dict):raise ValueError('installation_invalid')
        if (set(value)!={'format','source','container','current','previous','package_id','renderer_policy'}
                or value['format'] not in (FORMAT,INSTALL_FORMAT) or value['renderer_policy'] not in ('auto',*graphics.RENDERERS,'on12')
                or not isinstance(value['source'],str) or not isinstance(value['previous'],list)
                or len(value['previous'])>16 or not isinstance(value['package_id'],str)):
            raise ValueError('installation_invalid')
        self.instance(value['container'],value['current'])
        references=[];seen={value['current']}
        for item in value['previous']:
            if value['format']==FORMAT:
                if not isinstance(item,str) or not HEX.fullmatch(item):raise ValueError('installation_invalid')
                container=value['container']
                # Pre-release v1 lost old locations when the destination changed.
                # Recover only exact owned IDs in this app's original default;
                # never search drives or adopt an existing foreign directory.
                declared=graphics._plain(Path(container)/item)
                if not declared.exists():container=str(self.app/'Instances')
                item={'container':container,'instance':item}
            if not isinstance(item,dict) or set(item)!={'container','instance'}:raise ValueError('installation_invalid')
            if (not isinstance(item['instance'],str) or not HEX.fullmatch(item['instance']) or item['instance'] in seen
                    or not isinstance(item['container'],str) or not Path(item['container']).is_absolute()):
                raise ValueError('installation_invalid')
            seen.add(item['instance'])
            try:root=self.instance(item['container'],item['instance'])
            except (OSError,ValueError):
                if value['format']==FORMAT:raise ValueError('installation_invalid') from None
                # An old copy that was deleted, or whose drive is not connected, says nothing about the current one.
                # It is never touched without its owner marker (cleanup_instance reads it again).
                references.append(dict(item));continue
            references.append({'container':str(root.parent),'instance':root.name})
        policy=value['renderer_policy']
        if policy=='auto' or (policy!='dxvk' and policy not in self.supported_renderers()):
            policy='dxvk'
        value={**value,'format':INSTALL_FORMAT,'previous':references,'renderer_policy':policy}
        return value

    @staticmethod
    def old_copy(reference):
        """Where an older copy is: 'present', 'gone' (deleted) or 'away' (its drive or share is not connected)."""
        root=Path(reference['container'])/reference['instance']
        try:
            if os.path.lexists(root):return 'present'
            return 'gone' if Path(root.anchor).is_dir() else 'away'
        except OSError:return 'away'

    def retain_profile(self,raw):
        """The next setup takes saves and settings from the copy this record names (as after an uninstall)."""
        try:value=graphics._json(raw)
        except (OSError,ValueError):return
        if not isinstance(value,dict):return
        container,name=value.get('container'),value.get('current')
        if isinstance(container,str) and Path(container).is_absolute() and isinstance(name,str) and HEX.fullmatch(name):
            self.write(self.state/'retained-profile.json',{'container':container,'instance':name})

    def instance(self,container,name):
        if not isinstance(container,(str,Path)) or not container or not Path(container).is_absolute():raise ValueError('installation_invalid')
        if not isinstance(name,str) or not HEX.fullmatch(name):raise ValueError('installation_invalid')
        root=graphics._plain(Path(container)/name)
        marker=self.read(root/'desktop-owner.json')
        if marker!={'format':FORMAT,'owner':self.owner,'instance':name}:
            raise ValueError('installation_invalid')
        return root

    def game(self):
        value=self.installed()
        if value is None:raise ValueError('not_installed')
        return self.instance(value['container'],value['current'])

    def package_id(self,full=False):
        value=self.package_manifest() if full else install.package_metadata(self.package)
        if not value or not isinstance(value.get('files'),dict):raise ValueError('package_invalid')
        # GUI/backend-only updates do not require another 7 GB game copy.
        # Every file affecting the copied game/launch contract still participates.
        mapped=[*install.GRAPHICS_TOOLS,*install.DISPLAY_TOOLS,*install.DESKTOP_TOOLS,*install.LAN_LOBBY_TOOLS,
                ('offline-ui/launch_local.py',''),('installer/compatibility.py',''),
                ('installer/start.py',''),('installer/launch_lan.py',''),('installer/install.py',''),
                ('offline-ui/patch-spec.json',''),('offline-ui/join-menu-update.json',''),
                ('installer/lan_public_game.py',''),('offline-ui/lan-public-creation.json','')]
        mapped += [(name,'') for name in install.ACHIEVEMENT_PACKAGE_TOOLS]
        mapped += [(name,'') for name in install.CARTOGRAPHER_PACKAGE_TOOLS]
        mapped += [(name,'') for name in install.MULTIPLAYER_RESUME_TOOLS]
        names={('tools/'+name).lower() for name,_ in mapped}
        records={name:digest for name,digest in value['files'].items() if name in names or
                 name.startswith(('runtime/','payload/server/')) or name in
                 ('payload/uplay_r1_loader.dll','payload/graphics/d3d9.dll','tools/license.txt')}
        flags={key:value.get(key,False) for key in ('graphics_choice','display_selection','automatic_lan','desktop_launcher')}
        if value.get('achievement_notifications_disabled',False):flags['achievement_notifications_disabled']=True
        if value.get('cartographer_context',False):flags['cartographer_context']=True
        if value.get('multiplayer_castles',False):flags['multiplayer_castles']=True
        if value.get('multiplayer_resume',False):flags['multiplayer_resume']=True
        if value.get('midsummer_profile',False):
            flags['midsummer_profile']=True
            effects={'tools/'+name.lower() for name in install.MIDSUMMER_PACKAGE_TOOLS}
            records.update({name:digest for name,digest in value['files'].items() if name in effects})
        for key in ('platform_independent','main_package','gold_standalone','crossplay_mixed','alternate_renderers','compat_smaa_probe'):
            if value.get(key,False):flags[key]=True
        if value.get('platform_independent',False):
            import platform_standalone
            records.update({name:hashed for name,hashed in value['files'].items() if
                name.startswith(('payload/platform/','payload/gold/','payload/crossplay/')) or name in
                {'tools/installer/'+n for n in (*platform_standalone.TOOLS,'gold_support.py','release_policy.py')}})
            flags['platform_isolation']=value.get('platform_isolation')
        if value.get('windows_helpers',False):
            flags['windows_helpers']=True
            records.update({name:digest for name,digest in value['files'].items() if name=='tools/installer/windows_system.py'})
        return content.fingerprint({'files':records,'archive':value.get('patched_archive_sha256'),
             'flags':flags})

    @contextmanager
    def lock(self):
        path=graphics._plain(self.state/'operation.lock')
        with path.open('a+b') as stream:
            if stream.tell()==0:stream.write(b'0');stream.flush()
            stream.seek(0)
            try:msvcrt.locking(stream.fileno(),msvcrt.LK_NBLCK,1)
            except OSError:raise RuntimeError('operation_busy') from None
            try:yield
            finally:
                stream.seek(0);msvcrt.locking(stream.fileno(),msvcrt.LK_UNLCK,1)

    def probe(self,refresh=False):
        path=self.state/'graphics-probe.json'
        dll=graphics._plain(self.package/'Payload/Graphics/d3d9.dll')
        program=graphics._plain(self.package/'Payload/Graphics/S7GraphicsProbe.exe')
        manifest=self.package_manifest()
        signature=manifest['files'].get('payload/graphics/s7graphicsprobe.exe')
        if not signature or content.digest(program)!=signature or content.digest(dll)!=graphics.DXVK_SHA256:
            raise ValueError('package_invalid')
        adapters=sorted({screen['adapter'] for screen in self.displays()})
        if not refresh:
            try:
                previous=self.validate_probe(self.read(path,limit=65536))
            except (OSError,ValueError,TypeError):
                previous=None  # Generated telemetry can be rebuilt.
            if (previous is not None and previous['probe_sha256']==signature
                    and previous.get('renderer_sha256')==graphics.DXVK_SHA256
                    and previous['adapters']==adapters and previous['failure']!='probe_failed'):
                return previous
        graphics.ensure_closed()
        self.progress('graphics_probe')
        environment=dict(os.environ)
        for key in list(environment):
            if key.upper() in ('DXVK_CONFIG','DXVK_FILTER_DEVICE_NAME','DXVK_FILTER_DEVICE_UUID','DXVK_CONFIG_FILE'):
                del environment[key]
        environment.update(DXVK_CONFIG=graphics.SHADER_COMPATIBILITY,DXVK_LOG_LEVEL='none',
                           DXVK_STATE_CACHE='0',DXVK_SHADER_CACHE='0')
        devices=[];failure=None
        try:
            self.check_start_memory()
            # Keep user or wrapper dxvk.conf files out of this hardware test.
            with tempfile.TemporaryDirectory(prefix='graphics-probe-',dir=self.state) as scratch:
                config=Path(scratch)/'dxvk.conf'
                config.write_bytes(graphics.CONFIG)
                environment.update(DXVK_CONFIG_FILE=str(config),DXVK_LOG_PATH=scratch)
                result=subprocess.run([str(program),str(dll)],cwd=scratch,env=environment,
                    capture_output=True,timeout=25,creationflags=subprocess.CREATE_NO_WINDOW)
            parsed=json_record(result.stdout,65536)
            if set(parsed)!={'format','devices'} or parsed['format']!='s7-render-probe-v1':
                raise ValueError('probe_invalid')
            reported=parsed['devices']
            if not isinstance(reported,list) or len(reported)>16:
                raise ValueError('probe_invalid')
            if result.returncode not in (0,2) or (result.returncode==2 and reported):
                raise ValueError('probe_invalid')
            for name in reported:
                if not isinstance(name,str):
                    raise ValueError('probe_invalid')
                try:
                    choice.validate_choice({'format':choice.FORMAT,'choice':name})
                except ValueError:
                    continue  # The driver may leave one adapter description blank.
                if name not in devices:
                    devices.append(name)
            if not devices:failure='unsupported'
        except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):
            devices=[];failure='probe_failed'
        value=self.validate_probe({'format':'s7-desktop-probe-v1','probe_sha256':signature,
                                  'renderer_sha256':graphics.DXVK_SHA256,'adapters':adapters,
                                  'devices':devices,'failure':failure})
        self.write(path,value)
        return value

    def cached_graphics_probe(self):
        try:
            value=self.validate_probe(self.read(self.state/'graphics-probe.json',limit=65536))
            if value.get('renderer_sha256')==graphics.DXVK_SHA256:
                metadata=install.package_metadata(self.package)
                if value['probe_sha256']==metadata['files'].get('payload/graphics/s7graphicsprobe.exe'):
                    return value
        except (OSError,ValueError,TypeError):
            pass
        return {'devices':[], 'failure':None}

    @staticmethod
    def validate_probe(value):
        fields={'format','probe_sha256','devices','failure','adapters'}
        if (not isinstance(value,dict) or set(value) not in (fields,fields|{'renderer_sha256'})
                or value['format']!='s7-desktop-probe-v1' or not isinstance(value['devices'],list)
                or len(value['devices'])>16 or not isinstance(value['adapters'],list)
                or len(value['adapters'])>16 or value['failure'] not in (None,'unsupported','probe_failed')):
            raise ValueError('probe_invalid')
        hashes=[value['probe_sha256']] + ([value['renderer_sha256']] if 'renderer_sha256' in value else [])
        if (any(not isinstance(value,str) or not re.fullmatch('[0-9a-f]{64}',value) for value in hashes)
                or (value['failure'] is None) != bool(value['devices'])):
            raise ValueError('probe_invalid')
        for name in [*value['devices'],*value['adapters']]:
            if not isinstance(name,str):raise ValueError('probe_invalid')
            choice.validate_choice({'format':choice.FORMAT,'choice':name})
        return value

    def displays(self):
        # Windows answers with an error for a moment while a monitor wakes up or changes its mode.
        for attempt in range(3):
            if attempt:time.sleep(.2)
            try:found=display.enumerate_displays()[:2]
            except (OSError,ValueError,RuntimeError):continue
            self.displays_failed=False
            return found
        self.displays_failed=True
        return []

    def supported_renderers(self):
        metadata=install.package_metadata(self.package)
        renderers=graphics.RENDERERS if metadata.get('alternate_renderers') is True else ('dxvk',)
        import on12_pipeline
        # On12 (experimental) appears only with a qualified payload in this package.
        return (*renderers,'on12') if on12_pipeline.package_available(self.package) else renderers

    def network_setup_preferred(self, root=None):
        """The Windows network setup of the game copies is on unless the player switched it off.

        Only a saved deselection counts: format v2 with prepare false, written from the setup page whose box starts
        ticked. The earlier record (v1) came from a box that started empty, so its "false" was never a decision;
        it, a missing record and an unreadable one all mean on. The launcher runs with administrator rights, which
        is the one Windows question; with them the setup needs no further one."""
        try:
            record=self.read(self.state/'network-setup.json',limit=1024)
        except (OSError,ValueError):
            return True
        return not (isinstance(record,dict) and set(record)=={'format','prepare'}
                    and record['format']=='weplay-network-setup-v2' and record['prepare'] is False)

    def lan_rules_marker(self,root):
        """1 to 3 when this copy's own firewall rules are recorded, else None.

        2: for every network profile. 3: also the launcher's own Python, and a Gold copy has rules at all."""
        marker=self.read(root/'LocalData/desktop-firewall.json',limit=1024)
        key=hashlib.sha256(str(root).lower().encode('utf-8')).hexdigest()[:16].upper()
        for version in (3,2,1):
            if marker=={'format':'s7-private-firewall-v%d'%version,'key':key}:return version
        return None

    def ensure_network(self,root):
        """Before anything of this copy starts: its firewall rules exist, so Windows asks nothing while the game runs.

        Windows asks about a program the moment it listens without a rule for its path, and the path is new with
        every game copy (so after every update). This is on by default: only a saved deselection switches it off
        (network_setup_preferred). A copy of any edition that has no rules yet, or rules of an older form, gets
        them here, under the administrator rights the launcher already has. Nothing here can raise a Windows
        prompt: without administrator rights it does nothing. Own rules of copies that are gone are removed.
        Returns the codes of what could not be done (for the history; the start goes on)."""
        import windows_system
        failures=[]
        try:
            if os.name!='nt' or not windows_system.elevated() or not self.network_setup_preferred():return failures
            level=windows_system.capability(None,'network_rules')
            version=self.lan_rules_marker(root)
            # A helper older than 3 knows no Gold copy; one older than 2 writes the first form only.
            if (level>=3 or not self.is_gold(root)) and (version is None or version<min(level,3)):
                try:self.lan_rules(root,level)
                except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):
                    failures.append('network_private_lan_setup_failed')
            if level>=2:
                try:windows_system.firewall_sweep()
                except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):pass
        except (OSError,ValueError):
            failures.append('network_private_lan_setup_failed')
        for code in failures:self.emit('warning',code=code)
        return failures

    def lan_rules(self,root,level=None):
        """This copy's standing firewall rules, with the rule of the launcher's own Python where the helper knows it."""
        import windows_system
        if level is None:level=windows_system.capability(None,'network_rules')
        windows_system.lan_firewall(root,listener=windows_system.launcher_python(root) if level>=3 else None)

    def remember_network_setup(self, prepare):
        try:
            self.write(self.state/'network-setup.json',{'format':'weplay-network-setup-v2','prepare':prepare})
            return True
        except (OSError,ValueError):
            return False

    def prepare_install_network(self, root, gold):
        import platform_standalone
        import windows_system
        failures=[]
        try:
            if platform_standalone.enabled(root):
                try:platform_standalone.configure(root,'check')
                except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):
                    platform_standalone.configure(root)
        except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired) as error:
            code=getattr(error,'code',None)
            failures.append(code if code in ('network_isolation_cloud_path','network_helper_blocked')
                            else 'network_isolation_setup_failed')
        try:
            level=windows_system.capability(None,'network_rules')
            if not gold or level>=3:self.lan_rules(root,level)
        except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired):
            failures.append('network_private_lan_setup_failed')
        return failures

    def launch_renderer(self):
        policy=self.installed()['renderer_policy']
        if policy=='on12':return self.on12_renderer()
        return (policy,self.package) if policy!='dxvk' else None

    def allow_running_renderer(self):
        """A late join verifies the game copy while the game runs: admit the pinned On12 renderer files.

        An On12 start deploys dxwrapper, d3d9on12 and its ini beside the game (on12_pipeline.apply_renderer).
        Without this the catalog check of a running On12 game fails (crossplay_content_changed)."""
        import crossplay_content,on12_pipeline
        try:
            files=on12_pipeline.payload(None,directory=Path(self.package)/on12_pipeline.PACKAGE_DIRECTORY)
            pins=files['_pins']
            crossplay_content.allow_running_renderer({
                'd3d9.dll':{on12_pipeline.STUB_SHA256,on12_pipeline.DXVK_SHA256},
                'dxwrapper.dll':{on12_pipeline.WRAPPER_SHA256},
                'd3d9on12.dll':{pins[on12_pipeline.RUNTIME]},
                'dxwrapper.ini':on12_pipeline.dxwrapper_ini_pins()})
        except (OSError,ValueError,KeyError):
            crossplay_content.allow_running_renderer(None)

    def on12_renderer(self):
        """A prepared On12 session, or None: the game then starts with DXVK.

        Every start runs the compatibility probe against this PC's Windows
        d3d9.dll and checks the scene inputs derived from this copy's own
        Gfx.bba (docs/ON12-PRODUCT-INTEGRATION.md). The saved selection stays."""
        import on12_pipeline,platform_standalone
        root=self.game()
        try:
            files=on12_pipeline.payload(None,directory=Path(self.package)/on12_pipeline.PACKAGE_DIRECTORY)
            probe=on12_pipeline.compatibility(files)
            if not probe['ok']:raise ValueError('on12_incompatible_'+probe['stage'])
            selected=choice._load_choice(root)
            saved=quality.load(root)
            if saved['ShaderQuality']!=2:raise ValueError('on12_high_quality_required')
            if selected.get('display') is None:raise ValueError('on12_display_required')
            size=display.validate(selected['display'])
            settings=selected.get('on12')
            if self.without_remaster:settings={**(settings or on12_pipeline.SETTINGS),'remaster':'off'}
            # Only what On12 itself needs is made here. The launcher has the remaster data made before it starts the
            # game (make_remaster_data), or the player chose to play without the missing parts.
            shown=[]
            def tick(state):shown.append(1);self.data_progress(state)
            scene=on12_pipeline.scene_inputs(root,files,python=sys.executable,tick=tick)
            if shown:self.emit('progress',phase='starting',current=0,total=0)
            _,executable,_=platform_standalone.load(root)
            return ('on12',on12_pipeline.Session(root,executable,files,settings,(size['width'],size['height']),scene,
                    note=lambda code:self.emit('warning' if code=='on12_remaster_incomplete' else 'on12_note',code=code)))
        except (OSError,ValueError,RuntimeError,KeyError,subprocess.TimeoutExpired) as error:
            # Without the file or command line: they hold the Windows user name, and the history goes into support packages.
            reason=error.strerror if isinstance(error,OSError) else 'on12_timeout' if isinstance(error,subprocess.TimeoutExpired) else str(error)
            self.emit('warning',code='on12_fallback',reason=(reason or type(error).__name__)[:96])
            return None

    def data_progress(self,state):
        """One look at the generators for the launcher; raises Cancelled when the player stopped it."""
        if self.cancel.exists():raise Cancelled('cancelled')
        now=time.monotonic()
        if now-self.last_progress<.25:return
        self.last_progress=now
        left=state['left']
        self.emit('progress',phase='on12_data',current=int(state['share']*1000),total=1000,part=(state['part'] or '').removesuffix('.bin'),
                  done=state['done'],parts=state['parts'],elapsed=int(state['elapsed']),left=None if left is None else int(left))

    def on12_data(self):
        import on12_pipeline
        if not self.snapshot_supports_remaster():raise ValueError('renderer_unsupported')
        return on12_pipeline,self.game(),on12_pipeline.payload(None,directory=Path(self.package)/on12_pipeline.PACKAGE_DIRECTORY)

    def snapshot_supports_remaster(self):
        import on12_pipeline
        return 'on12' in self.supported_renderers() and on12_pipeline.remaster_available(self.package)

    def remaster_data_state(self):
        """State of the generated data. "needed": the next start wants it, and something can still be made."""
        pipeline,root,files=self.on12_data()
        state=pipeline.data_state(root,files)
        saved=choice._load_choice(root).get('on12')
        parts={name.removesuffix('.bin'):value for name,value in state['parts'].items()}
        return {'parts':len(parts),'ready':sum(value=='ready' for value in parts.values()),'bytes':state['bytes'],
                'missing':[name for name,value in parts.items() if value=='missing'],
                'failed':[name for name,value in parts.items() if value not in ('ready','missing')],
                'needed':self.installed()['renderer_policy']=='on12' and pipeline.wants_remaster(saved) and bool(state['todo'])}

    def game_languages(self,language=None):
        """The languages this copy contains and the saved one ('' = as before); with a language: save it first."""
        import game_language
        root=self.game();rows=game_language.offered(root)
        if language is not None:
            if language not in ('',*(row['code'] for row in rows)):raise ValueError('request_invalid')
            game_language.save(root,language)
        return {'languages':rows,'selected':game_language.load(root)}

    def tell_language(self,game):
        problem=getattr(game,'game_language_problem','')
        if problem:self.emit('warning',code=problem)

    def make_remaster_data(self,again):
        pipeline,root,files=self.on12_data()
        if shutil.disk_usage(root).free<REMASTER_DISK:raise ValueError('disk_low')
        pipeline.make_data(root,files,python=sys.executable,tick=self.data_progress,again=again)
        return self.remaster_data_state()

    def delete_remaster_data(self):
        pipeline,root,_=self.on12_data()
        graphics.ensure_closed()
        pipeline.delete_data(root)
        return self.remaster_data_state()

    def recover_launch_renderer(self, root=None):
        if root is None:
            try:root=self.game()
            except ValueError as error:
                if str(error) in ('not_installed','installation_invalid'):return
                raise
        import on12_pipeline
        if graphics._plain(root/on12_pipeline.JOURNAL).exists():
            import platform_standalone
            with graphics.session_lock(root):
                _,executable,_=platform_standalone.load(root)
                on12_pipeline.recover_renderer(root,executable,package=self.package)
        if not graphics._plain(root/graphics.RENDERER_JOURNAL).exists():return
        import platform_standalone
        with graphics.session_lock(root):
            graphics.ensure_closed()
            _,executable,_=platform_standalone.load(root)
            graphics.recover_launch_renderer(root,executable,self.package)

    def remember_lan_start(self, code):
        try:self.write(self.state/'lan-start.json',{'code':code})
        except (OSError,ValueError):pass

    def lan_discovery_port(self):
        try:
            value=self.read(self.state/'lan-discovery.json',limit=1024)
            if isinstance(value,dict) and set(value)=={'port'}:
                return validate_discovery_port(value['port'])
        except (OSError,ValueError):
            pass
        return DISCOVERY_PORT

    def save_lan_discovery_port(self,data):
        if set(data)!={'port'}:raise ValueError('request_invalid')
        port=validate_discovery_port(data['port'])
        self.write(self.state/'lan-discovery.json',{'port':port})
        return {'lan_discovery_port':port}

    def update_failure_resolved(self,status):
        """A Setup the player ran by hand after a failed update changes the version; the old failure is settled then."""
        from update_client import current
        try:sequence=current(self.app)['update_sequence']
        except (OSError,ValueError):return False
        if status.get('sequence')==sequence:return True
        path=self.state/'update-failure-seen.json'
        failure=hashlib.sha256(json.dumps(status,sort_keys=True).encode()).hexdigest()
        try:seen=self.read(path,{},limit=1024)
        except (OSError,ValueError):seen={}
        if isinstance(seen,dict) and seen.get('failure')==failure:return seen.get('sequence')!=sequence
        try:self.write(path,{'failure':failure,'sequence':sequence})
        except (OSError,ValueError):pass
        return False

    def snapshot(self,*,displays=None):
        value=self.installed()
        metadata=install.package_metadata(self.package)
        result={'installed':value is not None,'displays':self.displays() if displays is None else displays,
                'data_default':str(value['container'] if value else self.app/'Instances'),'source':str(self.game()) if value else '',
                'renderer_policy':value['renderer_policy'] if value else 'dxvk',
                'renderer_modes':self.supported_renderers(),
                'compat_smaa_supported':metadata.get('compat_smaa_probe',False),
                'network_setup_preferred':self.network_setup_preferred(self.game() if value else None),
                'lan_discovery_port':self.lan_discovery_port(),
                'probe':self.cached_graphics_probe(),
                'choice':{'format':choice.FORMAT,'choice':None,'simple_menu':True,'display':None},
                'quality':dict(quality.DEFAULTS),'player_name':'LocalPlayer','renderer':value['renderer_policy'] if value else 'dxvk',
                'current':None,'update_available':False,'needs_repair':False,'graphics_backup':'none',
                'maintenance_pending':len(value['previous']) if value else 0,
                'internet_available':metadata.get('internet_easytier',False) is True,
                'crossplay_available':metadata.get('crossplay_mixed',False) is True}
        result['updates_supported']=metadata.get('update_patcher',False) is True
        import on12_pipeline
        result['on12_remaster_supported']='on12' in result['renderer_modes'] and on12_pipeline.remaster_available(self.package)
        result['native_graphics_features']=[]
        result['native_graphics_scales']=[100]
        if value:
            import native_graphics_runtime
            native=native_graphics_runtime.available(self.game())
            result['native_graphics_features']=native['features']
            result['native_graphics_scales']=native['scales']
        result['update_last_error']=None
        if result['updates_supported']:
            from update_client import channel_selection,current
            try:result['update_channel']=channel_selection(self.state/'Updates',current(self.app))
            except (OSError,ValueError):pass
            try:
                update_status=self.read(self.state/'Updates/status.json',{},limit=8192)
                if isinstance(update_status,dict) and update_status.get('format')=='weplay-update-status-v1' and update_status.get('phase')=='failed':
                    code=update_status.get('code','')
                    if not self.update_failure_resolved(update_status):
                        result['update_last_error']=code if isinstance(code,str) and re.fullmatch('update_[a-z_]{1,48}',code) else 'update_install_failed'
            except (OSError,ValueError,TypeError):result['update_last_error']='update_invalid'
        result['discord_available']=metadata.get('discord_directory',False) is True
        result['directory_available']=metadata.get('game_directory',False) is True
        result['public_directory_available']=metadata.get('public_game_directory',False) is True
        result['directory_connected']=False
        if result['directory_available']:
            from game_directory import configured
            result['directory_connected']=configured(self.state) is not None
        result['discord_connected']=False;result['discord_publish_enabled']=False
        if result['discord_available']:
            from discord_credentials import connected,public_settings
            result['discord_connected']=connected(self.state)
            if result['discord_connected']:result['discord_publish_enabled']=public_settings(self.state)['publish_enabled']
        if value:
            root=self.game()
            result.update(current=str(root),update_available=value['package_id']!=self.package_id())
            backup=desktop_settings.graphics_backup(self,root)
            if backup is not None:result['graphics_backup']='confirmed' if backup[0] else 'previous'
            if self.is_gold(root):
                # Gold joins and hosts only crossplay lobbies, which use the directory too.
                crossplay=result['crossplay_available']
                result.update(edition='gold',single_player_only=True,
                    internet_available=False,discord_available=False,
                    directory_available=result['directory_available'] and crossplay,
                    public_directory_available=result['public_directory_available'] and crossplay,
                    visual_detail_supported=False,midsummer_tone_supported=False,
                    maximum_fx_supported=False)
                try:
                    self.verify_instance(root)
                    maximum=choice.lod_maximum(root)
                    result.update(choice=choice._read_choice(root),quality=quality.load(root),
                        visual_detail_supported=True,lod_steps_supported=maximum>1,lod_maximum=maximum,
                        midsummer_tone_supported=metadata.get('midsummer_profile',False))
                except (OSError,ValueError,RuntimeError):result['needs_repair']=True
                return result
            try:
                result['visual_detail_supported']=choice.visual_supported(root)
                result['lod_maximum']=choice.lod_maximum(root)
                result['lod_steps_supported']=result['lod_maximum']>1
                result['midsummer_tone_supported']=(root/'Launcher/reshade_runtime.py').is_file() and (root/'Launcher/WePlay-Midsummer.fx').is_file()
                choice._renderer(root,{})
                result.update(choice=choice._read_choice(root),quality=quality.load(root),
                              player_name=player_settings.load(root))
            except (OSError,ValueError,RuntimeError):result['needs_repair']=True
        return result

    def renderer(self,root,policy,probe=None):
        # Accept the optional third argument used by older standalone scripts.
        # This installs and verifies the files. Only the game needs a real GPU.
        if policy not in ('auto','dxvk','native'):raise ValueError('request_invalid')
        if self.is_gold(root):
            import gold_graphics
            gold_graphics.checked_root(root)
            return 'dxvk'
        # Keep the installed manifest canonical. Alternative DLLs are applied
        # only after the game and network content checks, under the session lock.
        wanted='dxvk'
        pending=graphics._plain(root/graphics.STATE/'transaction.json').exists()
        if not pending and choice._renderer(root,{})[0]==wanted:return wanted
        self.progress('graphics_apply')
        if self._settings_lock_held:
            graphics._change_locked(root,True,self.package/'Payload/Graphics/d3d9.dll')
        else:graphics.install(root,self.package/'Payload/Graphics/d3d9.dll')
        return 'dxvk'

    def restore_settings_renderer(self,root,mode,expected):
        if self.is_gold(root):
            if mode!='dxvk' or expected is not None:raise ValueError('preferences_invalid')
            import gold_graphics
            gold_graphics.checked_root(root)
            return
        if (root/graphics.STATE).exists():
            _,versions,_=graphics._load_state(root)
            if versions[mode=='dxvk'][graphics.COMPAT]!=expected:raise ValueError('preferences_invalid')
            graphics._change_locked(root,mode=='dxvk',self.package/'Payload/Graphics/d3d9.dll' if mode=='dxvk' else None)
        elif mode!='native' or desktop_settings.read(root/graphics.COMPAT)!=expected:
            raise ValueError('preferences_invalid')
        if desktop_settings.read(root/graphics.COMPAT)!=expected:raise ValueError('preferences_invalid')

    def recovery_display(self,screens):
        if not screens:return None
        target=next((screen for screen in screens if screen.get('primary')),screens[0])
        sizes=[(w,h) for w,h in target['resolutions'] if w<=1920 and h<=1080]
        if not sizes:return None
        width,height=max(sizes,key=lambda size:size[0]*size[1])
        return dict(device=target['device'],width=width,height=height,mode='windowed')

    def default_choice(self,root,renderer,probe,preferred=None):
        screens=self.displays()
        selected={'format':choice.FORMAT,'choice':None,'simple_menu':True,'display':None}
        if preferred is not None:
            selected=choice.validate_choice(preferred)
        target=None
        if screens:
            target=next((s for s in screens if selected.get('display') and
                         s['device']==selected['display']['device']),screens[0])
            if selected.get('display'):
                try:display.resolve(selected['display'],screens)
                except ValueError:selected['display']=None
            if selected.get('display') is None and (preferred is None or preferred.get('display') is not None):
                selected['display']=self.recovery_display(screens)
                if selected['display'] is not None:
                    target=next(screen for screen in screens if screen['device']==selected['display']['device'])
                    if (preferred is None and (selected['display']['width'],selected['display']['height'])
                            ==(target['width'],target['height'])):
                        selected['display']['mode']='borderless'
        elif selected.get('display') is not None and getattr(self,'displays_failed',False) is not True:
            selected['display']=None  # no such monitor; after a failed query the saved choice stays
        if renderer=='native':
            selected['choice']=None
            for name in ('midsummer_tone','enhanced_aa','contact_shadows','maximum_fx'):
                if name in selected:selected[name]=False
        elif selected['choice'] not in probe['devices'] or (
                target and selected['display'] is not None
                and selected['choice'].casefold()!=target['adapter'].casefold()):
            selected['choice']=None
        return selected

    def standalone_descriptor(self, record):
        import standalone
        bundled = Path(record['container']) == self.app/'Instances'
        return {'format': standalone.FORMAT if bundled else standalone.MANAGED_FORMAT,
                'instance': record['current'], 'package_id': record['package_id']}

    def recover_publication(self):
        """Recover the metadata pair under the desktop operation lock."""
        path=self.state/'installation-transaction.json';journal=self.read(path)
        if journal is None:return
        if (not isinstance(journal,dict) or set(journal)!={'format','owner','before','after','descriptor_before','descriptor_after'}
                or journal['format']!='weplay-install-publication-v1' or journal['owner']!=self.owner):
            raise ValueError('installation_invalid')
        before,after=journal['before'],journal['after']
        if before is not None:self.validate_installation(before)
        self.validate_installation(after)
        descriptor=self.app.parent/'standalone.json'
        db,da=journal['descriptor_before'],journal['descriptor_after']
        if (db is None)!=(da is None):raise ValueError('installation_invalid')
        for value,record in ((db,before),(da,after)):
            if value is not None and (record is None or value != self.standalone_descriptor(record)):
                raise ValueError('installation_invalid')
        current=self.read(self.state/'installation.json')
        portable=self.read(descriptor,limit=4096) if db is not None else None
        if current not in (before,after) or portable not in (db,da):raise ValueError('installation_invalid')
        if current==after and portable==da:
            # Only a fully verified target can complete an interrupted commit.
            self.verify_instance(self.instance(after['container'],after['current']))
            if after['package_id']!=self.package_id(full=True):raise ValueError('installation_invalid')
        else:
            if current!=before:
                if before is None:graphics._plain(self.state/'installation.json').unlink()
                else:self.write(self.state/'installation.json',before)
            if db is not None and portable!=db:self.write(descriptor,db)
        graphics._plain(path).unlink()

    def publish_installation(self,record):
        if self.package_manifest().get('platform_independent',False):
            import release_policy
            self.write(self.state/release_policy.FLOOR,release_policy.CONTRACT)
        before=self.read(self.state/'installation.json');descriptor=self.app.parent/'standalone.json'
        if before is not None:self.validate_installation(before)
        db=self.read(descriptor,limit=4096) if descriptor.is_file() else None
        da=None
        if db is not None:
            if before is None or db != self.standalone_descriptor(before):
                raise ValueError('standalone_invalid')
            da=self.standalone_descriptor(record)
        journal=self.state/'installation-transaction.json'
        self.write(journal,{'format':'weplay-install-publication-v1','owner':self.owner,
            'before':before,'after':record,'descriptor_before':db,'descriptor_after':da})
        try:
            self.write(self.state/'installation.json',record)
            if da is not None:self.write(descriptor,da)
        except BaseException:
            # A failed second write rolls back the active selection. A hard
            # interruption leaves the journal for the next locked startup.
            self.recover_publication()
            raise
        try:
            graphics._plain(journal).unlink()
        except OSError:
            # Both records committed. Keep this exact generation until its
            # journal can be retired before changing history again.
            self.emit('warning',code='cleanup_deferred')
            return False
        return True

    def preference_bytes(self,old):
        if old is None:return 0
        total=0
        for name in ('local-profile-id.txt','player-settings.json','graphics-choice.json','graphics-quality.json','game-language.json'):
            path=graphics._plain(old/'LocalData'/name)
            if path.is_file():total+=path.stat().st_size
        for folder in ('saves','ProfileRoot'):
            saves=graphics._plain(old/'LocalData'/folder)
            if saves.is_dir():
                for path in saves.rglob('*'):
                    path=graphics._plain(path)
                    if path.is_file():total+=path.stat().st_size
        return total

    def cleanup_preparations(self):
        folder=graphics._plain(self.state/'Preparations')
        if not folder.is_dir():return
        active=self.installed();pending=False
        for path in folder.glob('*.json'):
            if not HEX.fullmatch(path.stem):continue
            try:value=self.read(path)
            except ValueError:value=None
            if (not isinstance(value,dict) or set(value)!={'format','owner','container','instance','allocated'}
                    or value['format']!='weplay-preparation-v1' or value['owner']!=self.owner
                    or value['instance']!=path.stem or type(value['allocated']) is not bool
                    or not isinstance(value['container'],str) or not Path(value['container']).is_absolute()):
                # It names no folder this launcher may touch. Kept for a look, but it blocks no new installation.
                retained=folder/'Retained';retained.mkdir(exist_ok=True)
                os.replace(path,retained/(path.stem+'-unreadable.json'))
                pending=True
                continue
            root=graphics._plain(Path(value['container'])/value['instance'])
            if active and root==Path(active['container'])/active['current']:
                path.unlink();continue
            if not root.exists():path.unlink();continue
            if not value['allocated']:
                names=set()
                ownership_files={'desktop-owner.json','desktop-files.json'}
                for child in root.iterdir():
                    names.add(child.name)
                    if child.name not in ownership_files:
                        break
                if names:
                    marker={'format':FORMAT,'owner':self.owner,'instance':value['instance']}
                    empty={'format':FORMAT,'owner':self.owner,'files':{}}
                    if (not names<=ownership_files or self.read(root/'desktop-owner.json')!=marker
                            or ('desktop-files.json' in names and self.read(root/'desktop-files.json')!=empty)):
                        pending=True
                        continue
                    # Allocation was interrupted before any payload was
                    # copied. Remove only the exact receipts already written.
                    for name in sorted(names):
                        graphics._plain(root/name).unlink()
                root.rmdir();path.unlink()
                continue
            try:
                self.cleanup_instance(value['container'],value['instance'],elevate=False,prepared=True)
            except ValueError as error:
                if str(error) not in ('managed_copy_busy','firewall_remove_failed','ownership_invalid'):
                    raise
                pending=True
                continue
            except (OSError,subprocess.TimeoutExpired):
                pending=True
                continue
            # Keep a receipt for preserved personal/unknown/modified files.
            receipt=folder/'Retained';receipt.mkdir(exist_ok=True)
            self.write(receipt/path.name,value)
            path.unlink()
        if pending:self.emit('warning',code='cleanup_deferred')

    def transfer_preferences(self,old,new):
        # Same-PC update only. Renderer backup/journal, caches and live runtime
        # configuration are deliberately not migrated into another version.
        if shutil.disk_usage(new).free<self.preference_bytes(old)+64*1024*1024:
            raise ValueError('Nicht genug freier Speicher fuer die Spielstaende.')
        data=graphics._plain(new/'LocalData');data.mkdir(exist_ok=True)
        for name in ('local-profile-id.txt','player-settings.json','graphics-choice.json','graphics-quality.json','game-language.json'):
            source=graphics._plain(old/'LocalData'/name)
            if source.is_file():
                try:
                    if source.stat().st_size>65536:raise ValueError('preferences_invalid')
                    if name=='player-settings.json':player_settings.load(old)
                    elif name=='graphics-choice.json':choice._load_choice(old)
                    elif name=='graphics-quality.json':quality.load(old)
                except (OSError,ValueError):
                    self.emit('warning',code='preferences_reset');continue
                shutil.copyfile(source,graphics._plain(data/name))
        left_out=[]
        for folder in ('saves','ProfileRoot'):
            saves=graphics._plain(old/'LocalData'/folder)
            if not saves.is_dir():continue
            for path in saves.rglob('*'):graphics._plain(path)
            def copy_progress(source,target):
                source,target=map(graphics._plain,(source,target))
                # A newly prepared profile has empty directories. Never replace
                # an independently created/newer save while publishing repair.
                if target.exists():
                    if content.digest(source)!=content.digest(target):raise ValueError('profile_changed')
                    return str(target)
                try:
                    with source.open('rb') as incoming,target.open('xb') as outgoing:
                        shutil.copyfileobj(incoming,outgoing,1024*1024)
                    shutil.copystat(source,target,follow_symlinks=False)
                    same=content.digest(source)==content.digest(target)
                except OSError as error:
                    if disk_full(error):raise ValueError('disk_low') from error
                    # Written by the game for a look at a problem, nothing it reads: no reason to stop the update.
                    if source.suffix.lower() in PROFILE_REPORTS:
                        target.unlink(missing_ok=True);left_out.append(source.name)
                        return str(target)
                    raise ProfileFileError(source.relative_to(old/'LocalData')) from error
                if not same:raise ValueError('profile_changed')
                return str(target)
            shutil.copytree(saves,data/folder,dirs_exist_ok=True,copy_function=copy_progress)
        if left_out:self.emit('warning',code='reports_left_out')

    def transfer_shader_cache(self,old,new):
        """The shaders the graphics driver path has already built: without them the first minutes after every update
        stutter. History's profile folder carries the renderer's version in its name. Never a reason to stop an update."""
        try:
            place=Path('LocalData') if self.is_gold(new) else Path(graphics.STATE)/'cache'
            source=graphics._plain(old/place);target=graphics._plain(new/place)
            if not source.is_dir() or not target.is_dir():return
            files=[graphics._plain(path) for path in source.iterdir() if SHADER_CACHE.fullmatch(path.name) and path.is_file()]
            if any((target/path.name).exists() for path in files):return
            size=sum(path.stat().st_size for path in files)
            if len(files)>16 or size>1024**3 or shutil.disk_usage(new).free<size+1024**3:return
            try:
                for path in files:shutil.copy2(path,target/path.name)
            except OSError:
                for path in files:(target/path.name).unlink(missing_ok=True)  # never half a cache
        except (OSError,ValueError):pass

    @verified_operation
    def install_game(self,source,container=None,*,prepare_network=None):
        if prepare_network is not None and type(prepare_network) is not bool:
            raise ValueError('request_invalid')
        self.finalizing=False
        graphics.ensure_closed()
        self.recover_publication()
        self.cleanup_preparations()
        source=graphics._plain(source)
        previous=self.installed()
        managed=bool(previous and source==self.game())
        manifest=self.package_manifest()
        import release_policy
        release_policy.preserve_game(source,manifest)
        gold=self.is_gold(source) and manifest.get('gold_standalone',False)
        repairable=managed or (source/('gold-install.json' if gold else 'local-bundle.json')).is_file()
        supported=manifest.get('steam_history',False)
        old_copy=source if repairable else None
        if repairable:
            origin=self.repair_origin(source,gold,supported)
            if origin!=source:source,repairable,managed=origin,False,False
        if gold:
            import gold_support
            gold_support.inspect(self.package,source,managed=repairable)
        elif repairable:install.repair_source(source,steam_supported=supported,tools=self.package/'Tools')
        else:install.source_base(source,steam_supported=supported)
        # Never discard an older owned location to make room in the bounded
        # history. Retry its cleanup before allocating another full game copy.
        if previous and len(previous['previous'])>=16:
            self.clean_old(automatic=True)
            previous=self.installed()
            if len(previous['previous'])>=16:raise ValueError('cleanup_required')
        base=graphics._plain(container or (previous['container'] if previous else self.app/'Instances'))
        if previous:
            references=[{'container':previous['container'],'instance':previous['current']},*previous['previous']]
            # Selecting our existing copy means keep its storage location,
            # rather than nesting another full copy inside the old instance.
            owned=[Path(item['container'])/item['instance'] for item in references]
            if base in owned:base=base.parent
            if any(base.is_relative_to(path) for path in owned):raise ValueError('destination_invalid')
        if base==source or base.is_relative_to(source) or (source.is_relative_to(base) and old_copy is None):
            raise ValueError('destination_invalid')
        if base.is_relative_to(self.package) or self.package.is_relative_to(base):
            raise ValueError('destination_invalid')
        instance=uuid.uuid4().hex
        root=base/instance
        if manifest.get('platform_independent',False):
            from platform_standalone import validate_location
            validate_location(root,gold=gold)
        base.mkdir(parents=True,exist_ok=True)
        self.progress('source')
        old=old_copy if old_copy is not None else self.game() if previous else None
        if old is None:
            retained=self.read(self.state/'retained-profile.json')
            if retained:
                try:old=self.instance(retained['container'],retained['instance'])
                except (OSError,ValueError,KeyError):pass
        preparations=graphics._plain(self.state/'Preparations');preparations.mkdir(exist_ok=True)
        if len(list(preparations.glob('*.json')))>=32:raise ValueError('cleanup_required')
        pending=preparations/(instance+'.json')
        allocation={'format':'weplay-preparation-v1','owner':self.owner,'container':str(base),'instance':instance,'allocated':False}
        self.write(pending,allocation)
        tracked={}
        def created(target):
            if target!=root:raise ValueError('ownership_invalid')
            self.write(root/'desktop-owner.json',{'format':FORMAT,'owner':self.owner,'instance':instance})
            self.write(root/'desktop-files.json',{'format':FORMAT,'owner':self.owner,'files':tracked})
            allocation['allocated']=True;self.write(pending,allocation)
        def track(path,digest):
            relative=graphics._plain(path).relative_to(root).as_posix().lower()
            if relative.startswith('localdata/'):raise ValueError('ownership_invalid')
            tracked[relative]=digest
            self.write(root/'desktop-files.json',{'format':FORMAT,'owner':self.owner,'files':tracked})
        options={'managed':True} if repairable else {}
        try:
            with verified_copy.installing(gold_support if gold else None):
                if gold:
                    gold_support.prepare(self.package,source,root,network_runtime=self.package_manifest().get('internet_easytier',False),
                        managed=repairable,on_created=created,tracker=track,progress=self.progress)
                else:
                    install.prepare(self.package,source,root,emit=lambda text:self.emit('log',text=text),progress=self.progress,
                        publish_starters=False,additional_bytes=self.preference_bytes(old),on_created=created,tracker=track,**options)
                self.approve_online_files(source,root,tracked,track)
                if old:
                    self.transfer_preferences(old,root)
                    if self.is_gold(old)==gold:
                        backup=desktop_settings.graphics_backup(self,old)
                        if backup is not None:
                            desktop_settings.remember_graphics(self,root,backup[1],confirmed=backup[0])
                policy=previous['renderer_policy'] if previous else 'dxvk'
                if policy not in self.supported_renderers():policy='dxvk'
                probe=self.cached_graphics_probe()
                mode=self.renderer(root,'dxvk')
                if old and self.is_gold(old)==gold:self.transfer_shader_cache(old,root)
                with graphics.session_lock(root):
                    selected=self.default_choice(root,mode,probe,choice._load_choice(root) if old and self.is_gold(old)==gold else None)
                    if old is None and policy=='dxvk' and manifest.get('midsummer_profile',False):
                        selected['enhanced_aa']=True
                    choice.save_choice(root,selected,renderer=policy)
                    self.write(root/quality.FILE,quality.without_game_aa(
                        quality.load(root),policy=='dxvk' and selected.get('enhanced_aa',False)))
                self.progress('verify')
                verified=self.verify_instance(root)
                self.record_ownership(root,verified)
                accepted=self.online_files_accepted(root)
            record={'format':INSTALL_FORMAT,'source':previous['source'] if managed else str(source),'container':str(base),'current':instance,
                    'previous':([{'container':previous['container'],'instance':previous['current']},*previous['previous']] if previous else []),
                    'package_id':self.package_id(),'renderer_policy':policy}
            self.progress('finish')
            history_writable=self.publish_installation(record)
        except BaseException:
            self.finalizing=True
            try:self.cleanup_preparations()
            except (OSError,ValueError,subprocess.TimeoutExpired):self.emit('warning',code='cleanup_deferred')
            raise
        if old is not None:
            # Its saves are in the new copy now; a later setup must not bring this older state back.
            try:graphics._plain(self.state/'retained-profile.json').unlink(missing_ok=True)
            except OSError:self.emit('warning',code='cleanup_deferred')
        try:pending.unlink()
        except OSError:self.emit('warning',code='cleanup_deferred')
        network_failures=[]
        if prepare_network is not None and not self.remember_network_setup(prepare_network):
            network_failures.append('network_setup_preference_failed')
        if prepare_network:
            self.progress('network_setup')
            network_failures.extend(self.prepare_install_network(root,gold))
        # Publish and verify first. Only then retire the old owned game files;
        # cleanup failure must not turn a successful installation into failure.
        self.finalizing=True
        waiting=0
        if history_writable:
            try:waiting=self.clean_old(automatic=True).get('permission',0)
            except (OSError,ValueError,subprocess.TimeoutExpired):self.emit('warning',code='cleanup_deferred')
        return {**self.snapshot(),'network_setup_failures':network_failures,'cleanup_permission':waiting,
                'online_files_differ':not accepted}

    def record_ownership(self,root,manifest=None):
        self.write(root/'desktop-files.json',self.ownership_record(root,manifest))

    def ownership_record(self,root,manifest=None):
        manifest=manifest or (self.verify_instance(root) if self.is_gold(root) else content.load(root/'compatibility.json'))
        files=dict(manifest['files'])
        # Runtime files were byte-verified by prepare; reuse those package hashes.
        package=self.package_manifest()
        if not self.is_gold(root):files.update({name:digest for name,digest in package['files'].items() if name.startswith('runtime/')})
        # Only generated metadata is owned. Never adopt an unknown root or
        # repair/staging file merely because it appeared during preparation.
        generated=('desktop-owner.json','compatibility.json','local-bundle.json','ArchiveStage/manifest.json',
            'ArchiveStage/Base/BBA/Interface.bba','ArchiveStage/Data/Base/BBA/Interface.bba',
            install.REPAIR+'/files.json',*(install.REPAIR+'/'+name for name in install.REPAIR_INPUTS))
        for name in generated:
            path=graphics._plain(root/name)
            if path.is_file():files[name.lower()]=content.digest(path)
        return {'format':FORMAT,'owner':self.owner,'files':files}

    @verified_operation
    def save_settings(self,request,*,remember_previous=True):
        gold=self.is_gold()
        if set(request)!={'renderer_policy','choice','quality','player_name'}:raise ValueError('request_invalid')
        policy=request['renderer_policy']
        if policy not in self.supported_renderers():raise ValueError('request_invalid')
        root=self.game();graphics.ensure_closed()
        manifest=self.package_manifest()
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        selected=choice.validate_choice(request['choice']);quality_value=quality.validate(request['quality'])
        smaa_supported=policy=='dxvk' or (policy in graphics.ASYNC_RENDERERS and manifest.get('compat_smaa_probe',False))
        if not smaa_supported and selected.get('enhanced_aa',False):
            selected['enhanced_aa']=False
        quality_value=quality.without_game_aa(quality_value,selected.get('enhanced_aa',False))
        if policy=='on12':
            # The On12 scene inputs exist for high shader quality; FSR replaces the game's AA.
            if selected.get('display') is None:raise ValueError('on12_display_required')
            import on12_pipeline
            on12_pipeline.render_size((selected['display']['width'],selected['display']['height']),
                                      on12_pipeline.validate_settings(selected.get('on12'))['upscale'])
            quality_value={**quality_value,'ShaderQuality':2,'Antialiasing':0}
            selected['enhanced_aa']=False
        # Canonical key order, exactly as save_choice writes it: the settings
        # transaction compares the planned bytes with the written file.
        selected=choice.validate_choice(selected)
        if gold:
            import gold_graphics
            gold_graphics.validate(root,selected)
        choice._require_visual_support(root,selected)
        import native_graphics_runtime
        native_graphics_runtime.require(root,selected,renderer=policy,quality=quality_value)
        player_settings.player_name(request['player_name'])
        probe=self.cached_graphics_probe()
        screens=self.displays()
        # Reject invalid display/GPU requests before making any profile change.
        if selected.get('display') is not None:display.resolve(selected['display'],screens)
        if policy=='dxvk' and selected['choice'] is not None and selected['choice'] not in probe['devices']:
            raise ValueError('renderer_unsupported')
        if policy=='dxvk' and selected.get('display') is not None:
            display.resolve(selected['display'],screens,renderer='dxvk',gpu=selected['choice'])
        prepare_effects=policy=='dxvk' and any(selected.get(name,False) for name in choice.RESHADE_OPTIONS)
        if prepare_effects:
            import reshade_runtime
            reshade_runtime.require_layer_path(root)
        with graphics.session_lock(root):
            # Validate all old user records before staging their before-images.
            before=desktop_settings.current_graphics(self,root);player_settings.load(root)
            after=dict(renderer_policy=policy,choice=selected,quality=quality_value)
            if remember_previous and after!=before and desktop_settings.graphics_backup(self,root) is None:
                desktop_settings.remember_graphics(self,root,before,confirmed=False)
            if prepare_effects:
                if gold:gold_graphics.prepare_effects(root,selected,cancelled=lambda:self.cancel.exists(),progress=self.progress)
                else:
                    reshade_runtime.prepare(root,options=selected,cancelled=lambda:self.cancel.exists(),progress=self.progress)
            if self.cancel.exists():raise Cancelled('cancelled')
            value=self.installed();value['renderer_policy']=policy
            planned={'choice':graphics.encoded(selected),'quality':graphics.encoded(quality_value),
                     'player':json.dumps({'format':player_settings.FORMAT,'display_name':request['player_name']},ensure_ascii=True).encode('ascii'),
                     'installation':graphics.encoded(value)}
            transaction=desktop_settings.Transaction.begin(self,root,choice._renderer(root,{})[0],planned)
            self.operation_state('critical');self._settings_lock_held=True
            try:
                transaction.check()
                self.renderer(root,'dxvk')
                transaction.check()
                choice.save_choice(root,selected,renderer=policy)
                transaction.check()
                self.write(root/quality.FILE,quality_value)
                transaction.check()
                player_settings.save(root,request['player_name'])
                transaction.check()
                self.write(self.state/'installation.json',value)
                owned=self.ownership_record(root)
                transaction.ownership(graphics.encoded(owned))
                transaction.check()
                self.write(root/'desktop-files.json',owned)
                transaction.commit()
            except BaseException:
                transaction.rollback()
                raise
            finally:
                self._settings_lock_held=False;self.operation_state('idle')
        # The generation has committed. A failed UI refresh must not undo it.
        committed=dict(renderer_policy=policy,choice=selected,quality=quality_value,
                       player_name=request['player_name'],renderer=policy)
        try:result=self.snapshot(displays=screens);refresh_failed=False
        except (OSError,ValueError,RuntimeError):result={};refresh_failed=True
        return {**result,'settings_committed':True,'committed_settings':committed,'refresh_failed':refresh_failed}

    def restore_graphics(self,root):
        screens=self.displays()
        backup=desktop_settings.graphics_backup(self,root)
        renderers=self.supported_renderers()
        settings=backup[1] if backup else dict(
            renderer_policy='native' if 'native' in renderers else 'dxvk',
            choice=dict(format=choice.FORMAT,choice=None,simple_menu=True,display=self.recovery_display(screens)),
            quality=dict(quality.DEFAULTS))
        selected=dict(settings['choice'])
        policy=settings['renderer_policy']
        if policy not in renderers:policy='dxvk'
        if policy=='dxvk' and selected['choice'] not in self.cached_graphics_probe()['devices']:
            selected['choice']=None
        try:
            display.resolve(selected.get('display'),screens,renderer=policy,gpu=selected['choice'])
        except display.DisplayUnavailable:
            selected.update(choice=None,display=self.recovery_display(screens))
        return self.save_settings(dict(renderer_policy=policy,choice=selected,quality=settings['quality'],
                                       player_name=player_settings.load(root)),remember_previous=False)

    @contextmanager
    def graphics_startup(self,root):
        startup=desktop_settings.GraphicsStartup(self,root)
        try:
            yield startup
        except (ValueError,RuntimeError) as error:
            if ((startup.observed and not startup.ready and str(error)=='game_failed')
                    or isinstance(error,display.DisplayUnavailable)
                    or str(error) in ('renderer_unsupported','on12_start_failed')):
                backup=desktop_settings.graphics_backup(self,root)
                restored=False
                try:
                    if backup is not None and backup[1]!=desktop_settings.current_graphics(self,root):
                        self.restore_graphics(root)
                        restored=True
                except (OSError,ValueError,RuntimeError):
                    self.emit('warning',code='graphics_restore_failed')
                if restored:raise ValueError('graphics_start_reverted') from error
            raise

    @verified_operation
    def recover_settings(self):
        if not (self.state/desktop_settings.NAME).exists():return
        self.package_manifest();root=self.game();graphics.ensure_closed()
        with graphics.session_lock(root):
            self.operation_state('critical')
            try:desktop_settings.recover(self,root)
            finally:self.operation_state('idle')

    def recovery_status(self):return desktop_settings.recovery_status(self)

    def resolve_recovery(self,request):
        graphics.ensure_closed()
        if request.get('action')=='restore_previous':self.package_manifest()
        # The caller owns the desktop lock. Resolution never imports foreign
        # settings into the managed generation; their full bytes are backed up.
        return desktop_settings.resolve_conflict(self,request)

    def network_id(self,root):
        return content.network_id(content.load(root/'compatibility.json'))

    def alternatives(self,root):
        current=content.load(root/'compatibility.json')
        if (root/graphics.STATE).is_dir():
            _,versions,_=graphics._load_state(root,full_inventory=False)
            return {('dxvk' if enabled else 'native'):content.network_id(json.loads(values[graphics.COMPAT]))
                    for enabled,values in versions.items()}
        before=graphics.encoded(current)
        return {'native':content.network_id(current),'dxvk':content.network_id(json.loads(graphics._expected(before)))}

    def lan_list(self):
        if self.is_gold():raise ValueError('gold_single_player_only')
        root=self.game();interfaces=enumerate_interfaces();directory=LanDiscovery(interfaces,port=self.lan_discovery_port())
        expected=self.network_id(root);alternatives=self.alternatives(root)
        rooms=directory.list_rooms(timeout=1)
        def status(room):
            if room.compatible(expected):return 'ready'
            return 'switch' if room.content_id==alternatives.get('dxvk') else 'different'
        return {'networks':[{'key':i.address,'name':i.name} for i in interfaces],
                'rooms':[{'key':r.room_id,'network':r.local_interface.address,'name':r.name,
                          'members':r.members,'capacity':r.capacity,'status':status(r)} for r in rooms]}

    @staticmethod
    def validate_lan(request):
        if not isinstance(request,dict) or set(request)!={'player_name'}:raise ValueError('request_invalid')
        player_settings.player_name(request['player_name'])

    def align_lan(self,request,*,discovery_port=None,shared=False):
        self.validate_lan(request)
        from lan_autoconnect import discover_preferred
        self.progress('lan_search')
        if discovery_port is None:discovery_port=self.lan_discovery_port()
        root=self.game();interfaces=enumerate_interfaces();directory=LanDiscovery(interfaces,port=discovery_port)
        # DXVK is required on this PC; discovery cannot select another pipeline.
        self.renderer(root,'dxvk')
        current=self.network_id(root)
        # A normal start is served by this PC's own coordinator (own_lan_hub): other PCs' coordinators, of whatever
        # version or number, do not block or change it. The LAN start joins the group in the network.
        if shared:
            launch_auto_lan.wait_private_hub(directory,interfaces,progress=self.progress,
                cancel_check=lambda:self.progress('lan_search'))
        room=discover_preferred(directory if shared else OwnCoordinators(directory,interfaces),current,
            progress=self.progress,cancel_check=lambda:self.progress('lan_search'))
        if room is not None and current!=room.content_id:raise ValueError('version_mismatch')

    def connect_discord(self,data):
        if not self.package_manifest().get('discord_directory',False):raise ValueError('discord_unavailable')
        if not isinstance(data,dict) or set(data)!={'channel'}:raise ValueError('request_invalid')
        from internet_private_channel import PrivateChannel
        from discord_credentials import parse,store,FORMAT
        from discord_directory import check_connection
        with PrivateChannel(data['channel']) as channel:
            url,key=parse(channel.read())
            check_connection(url,key)
            store(url,key)
            self.write(self.state/'discord-directory.json',{'format':FORMAT,'origin':url,'publish_enabled':False})
        return {'connected':True}

    def check_updates(self):
        if not self.read(self.package/'package.json',{}).get('update_patcher',False):raise ValueError('update_unavailable')
        from update_client import check
        return check(self.app,progress=self.progress,cancelled=lambda:self.cancel.exists())

    def list_update_versions(self):
        if not self.read(self.package/'package.json',{}).get('update_patcher',False):raise ValueError('update_unavailable')
        from update_client import list_versions
        return list_versions(self.app,progress=self.progress,cancelled=lambda:self.cancel.exists())

    def change_update_channel(self,data):
        if not self.read(self.package/'package.json',{}).get('update_patcher',False):raise ValueError('update_unavailable')
        if not isinstance(data,dict) or set(data)!={'channel'}:raise ValueError('request_invalid')
        from update_client import set_channel
        return set_channel(self.app,data['channel'])

    def install_update(self,data):
        if not self.read(self.package/'package.json',{}).get('update_patcher',False):raise ValueError('update_unavailable')
        if (not isinstance(data,dict) or set(data) not in ({'sequence'},{'sequence','selected'})
                or type(data['sequence']) is not int or data['sequence']<1 or data.get('selected',True) is not True):
            raise ValueError('request_invalid')
        if self.cancel.exists():raise Cancelled('cancelled')
        graphics.ensure_closed()
        from update_client import process_info,prepare,start_handoff,remove_owned_job
        parent=process_info(os.getppid())
        if graphics._plain(parent['path'])!=self.app/'S7Launcher.exe':raise ValueError('update_parent_invalid')
        prepared=prepare(self.app,parent['pid'],parent['started_ticks'],progress=self.progress,
                         expected_sequence=data['sequence'],selected='selected' in data,cancelled=lambda:self.cancel.exists())
        # The last download progress notification precedes final verification.
        # A cancellation during that work must never authorize an installer.
        if self.cancel.exists():
            try:remove_owned_job(self.app,prepared['job'])
            except (OSError,ValueError):pass
            raise Cancelled('cancelled')
        # Once the verified helper owns the handoff, interrupting it can leave
        # two installers racing. Retain ownership until its ready/error result.
        self.operation_state('critical')
        try:
            started=start_handoff(self.app,prepared['job'])
            return {'handoff':True,'version':started['version']}
        finally:self.operation_state('idle')

    def disconnect_discord(self):
        if not self.package_manifest().get('discord_directory',False):raise ValueError('discord_unavailable')
        from discord_credentials import load,remove
        value=load(self.state)
        if value:remove(value[0])
        graphics._plain(self.state/'discord-directory.json').unlink(missing_ok=True)
        return {'connected':False}

    @verified_operation
    def internet_play(self,request,*,host):
        if self.is_gold():raise ValueError('gold_single_player_only')
        if not self.package_manifest().get('internet_easytier',False):
            raise ValueError('package_invalid')
        required={'player_name','channel','mode','direct_endpoint','internet_consent'} if host else {'player_name','channel','internet_consent'}
        optional={'publish_discord','public_lobby'} if host else {'publish_discord'}
        if not isinstance(request,dict) or not required<=set(request) or set(request)-required-optional:raise ValueError('request_invalid')
        if type(request['internet_consent']) is not int or request['internet_consent']!=1:raise ValueError('internet_consent_required')
        publish=request.get('publish_discord',False)
        if type(publish) is not bool:raise ValueError('request_invalid')
        public=request.get('public_lobby',publish)
        if type(public) is not bool or (publish and not public) or (public and not host):raise ValueError('request_invalid')
        if public and not publish and not self.package_manifest().get('public_game_directory',False):raise ValueError('directory_unavailable')
        if publish:
            from discord_credentials import connected
            if not self.package_manifest().get('discord_directory',False) or not connected(self.state):
                raise ValueError('discord_not_connected')
        if public and 'publish_discord' in request and self.package_manifest().get('discord_directory',False):
            from discord_credentials import public_settings
            preferences=public_settings(self.state)
            if preferences:
                preferences['publish_enabled']=publish;self.write(self.state/'discord-directory.json',preferences)
        self.validate_lan({'player_name':request['player_name']})
        if host and (request['mode'] not in ('assisted','direct') or
                (request['mode']=='direct')!=(request['direct_endpoint'] is not None)):
            raise ValueError('request_invalid')
        from internet_private_channel import PrivateChannel
        from internet_room import InternetError, parse, endpoint
        with PrivateChannel(request['channel'],cancel_check=lambda:self.progress('internet_connect')) as channel:
            invitation=channel.read()
            if (invitation is None)!=host:raise InternetError('internet_invitation_invalid')
            if not host:parse(invitation)
            elif request['mode']=='direct':endpoint(request['direct_endpoint'])
            options={'invitation':invitation,'mode':request.get('mode','assisted'),
                     'direct_endpoint':request.get('direct_endpoint'),'publish_discord':publish,'public_lobby':public,'internet_consent':1}
            return self.play({'player_name':request['player_name']},internet=options,
                             invitation_ready=channel.invitation_ready)

    def directory_connect(self,data):
        if not self.package_manifest().get('game_directory',False):raise ValueError('directory_unavailable')
        if not isinstance(data,dict) or set(data)!={'channel'}:raise ValueError('request_invalid')
        from internet_private_channel import PrivateChannel
        from game_directory import parse_code, listing, FORMAT
        with PrivateChannel(data['channel']) as channel:url,game=parse_code(channel.read())
        listing(url)
        self.write(self.state/'game-directory.json',{'format':FORMAT,'origin':url,'explicit_override':True})
        return {'connected':True,'game_id':game}

    def lobby_catalog(self,manifest=None):
        """Catalog digest of crossplay lobbies, or None without crossplay in this package (manifest: one this
        operation verified already)."""
        metadata=install.package_metadata(self.package)
        if metadata.get('crossplay_mixed',False) is not True:return None
        try:
            import crossplay_content
            return crossplay_content.package_catalog(self.package,manifest or self.package_manifest()).digest.hex()
        except (OSError,ValueError):return None

    def online_catalog(self,root):
        """(catalog, edition) of a copy for WePlay Online, or None without crossplay in this package."""
        metadata=install.package_metadata(self.package)
        if metadata.get('crossplay_mixed',False) is not True:return None
        import crossplay_content,crossplay_session,platform_standalone
        _,executable,_=platform_standalone.load(root)
        edition=crossplay_session.EXECUTABLE_EDITIONS.get(content.digest(executable))
        if edition is None:return None
        return crossplay_content.read(self.package/crossplay_content.PACKAGE_CATALOG),edition

    def online_file_differences(self,root):
        """Which game files keep this copy out of WePlay Online: {'extra','missing','changed'}, or None without crossplay.

        Names in the spelling of the catalog; extra files in their own. The hashes are those of the copy's own list,
        no game file is read."""
        found=self.online_catalog(root)
        if found is None:return None
        import crossplay_content
        catalog,edition=found
        scope=crossplay_content.GAME_SCOPE[edition]
        approved={name:digest for name,digest in catalog.profiles[edition-1] if name.startswith(scope+'/')}
        known={name.casefold():name for name in approved}
        listed=self.read(root/('gold-install.json' if edition==1 else 'compatibility.json'))['files']
        listed={name.casefold():digest for name,digest in listed.items()}
        present={path.relative_to(root).as_posix() for path in (root/scope).rglob('*') if path.is_file()}
        there={name.casefold() for name in present}
        running=crossplay_content.running_renderer(root)
        needed={key:name for key,name in known.items() if not crossplay_content.unused_by_game(key)}
        return {'extra':sorted(name for name in present if name.casefold() not in known and name.casefold() not in running),
                'missing':sorted(name for key,name in needed.items() if key not in there and key not in running),
                'changed':sorted(name for key,name in needed.items() if key in there and key in listed
                    and listed[key]!=approved[name]
                    and not catalog.renderer_adapter(edition,name,approved[name],listed[key]))}

    def online_files_accepted(self,root):
        """The check a room makes, asked before the player meets it. True also without crossplay in this package."""
        found=self.online_catalog(root)
        if found is None:return True
        try:found[0].verify(root,found[1])
        except ValueError:return False
        return True

    def original_games(self,source,gold):
        """Folders that may hold an unchanged file of this edition, the chosen one first. Read only."""
        previous=self.installed()
        found=[source]
        if previous:
            try:found.append(self.game())
            except (OSError,ValueError):pass
            if previous['source']:found.append(Path(previous['source']))
        try:found+=game_detection.candidates()
        except OSError:pass
        roots=[]
        for folder in found:
            for root in ((folder,folder/'Settlers 7') if gold else (folder,folder/'Data')):
                if root not in roots and (root/('Data' if gold else 'Base')).is_dir():roots.append(root)
        return roots

    def repair_origin(self,source,gold,supported):
        """The folder a repair of this copy reads: the copy itself, or its original when files of the copy are damaged.

        A repair with the copy as its source stopped at the first damaged or missing game file, although the intact
        original was on the same PC."""
        exe='Data/Base/_Dbg/Bin/Release/Settlers7R.exe' if gold else 'Base/Bin/Settlers7R.exe'
        try:
            if gold:
                import gold_support
                gold_support.inspect(self.package,source,managed=True)
                inputs,files=gold_support.module(self.package/gold_support.FOLDER).repair_inputs(source)
            else:files,inputs=install.repair_source(source,steam_supported=supported,tools=self.package/'Tools')
            proven=self.proven_files(source)
            if all(name in inputs or proven.get(name.lower())==digest or content.digest(content.member(source,name))==digest
                   for name,digest in files.items()):return source
        except (OSError,ValueError,KeyError,TypeError,AttributeError):pass
        # The same edition only: History's executable is never changed in a copy, Gold's original has one known hash.
        wanted=None
        for kept in () if gold else (source/exe,source/install.REPAIR/exe):
            try:wanted=content.digest(kept)
            except OSError:continue
            if wanted in (install.EXPECTED_EXE,install.STEAM_EXE):break
            wanted=None
        for root in self.original_games(source,gold):
            try:
                if (root==source or any((root/name).exists() for name in ('gold-install.json','local-bundle.json'))
                        or not gold and (wanted is None or content.digest(content.member(root,exe))!=wanted)):continue
                if gold:
                    gold_support.inspect(self.package,root)
                else:install.source_base(root,steam_supported=supported)
                return root
            except (OSError,ValueError):continue
        return source

    def approve_online_files(self,source,root,tracked,track):
        """Give a fresh copy exactly the files WePlay Online admits, in every edition.

        A copy takes every file of the chosen folder, and a repair took them again from the copy itself: one added,
        changed or missing file refused every room after every reinstall and repair (player report 2026-12-27).
        Added files are left out of the copy, and kept beside it when the source was a WePlay copy itself. A changed or
        missing file is taken from any original on this PC that has it unchanged. What no folder has stays as it is and
        is reported. The chosen folder is never written."""
        differences=self.online_file_differences(root)
        if not differences or not any(differences.values()):return
        catalog,edition=self.online_catalog(root)
        gold=edition==1
        if not gold:
            # WePlay's own files: set up later (the renderer) or already (the adapter), never taken from another folder. An old
            # copy holds the renderer's files; taken from there, the renderer's own setup refused them and every repair ended.
            for kind in ('missing','changed'):
                differences[kind]=[name for name in differences[kind] if name.lower() not in install.GENERATED_BASE]
        approved=dict(catalog.profiles[edition-1])
        removed,replaced=set(),{}
        own=any((source/file).is_file() for file in ('gold-install.json','local-bundle.json'))
        for name in differences['extra']:
            path=graphics._plain(root/name)
            if own:
                # The copy was its own source: this may be the player's only one, and the old copy is deleted later.
                kept=graphics._plain(root.parent/LEFT_OUT/root.name/name);kept.parent.mkdir(parents=True,exist_ok=True)
                os.replace(path,kept)
            else:path.unlink()
            # A room refuses some folder names even when they are empty.
            for folder in path.parents:
                if folder==root or any(folder.iterdir()):break
                folder.rmdir()
            removed.add(name.casefold());tracked.pop(name.casefold(),None)
        donors=self.original_games(source,gold) if differences['missing'] or differences['changed'] else ()
        for name in (*differences['missing'],*differences['changed']):
            target=graphics._plain(root/name)
            for donor in donors:
                incoming=target.with_name(target.name+'.weplay-new')
                try:
                    origin=content.member(donor,name)
                    if not origin.is_file() or content.digest(origin)!=approved[name]:continue
                    target.parent.mkdir(parents=True,exist_ok=True)
                    try:
                        shutil.copyfile(origin,incoming)
                        if content.digest(incoming)!=approved[name]:continue
                        os.replace(incoming,target)
                    finally:incoming.unlink(missing_ok=True)
                except (OSError,ValueError):continue
                replaced[name]=approved[name];track(target,approved[name])
                break
        # The copy's own lists: its later checks and the next repair start from the approved files.
        lists=((('gold-development.json','source_files'),('gold-install.json','files')) if gold else
               (('compatibility.json','files'),(install.REPAIR+'/files.json','files')))
        for file,key in lists:
            value=self.read(root/file)
            files={name:digest for name,digest in value[key].items() if name.casefold() not in removed}
            spelled={name.casefold():name for name in files}
            for name,digest in replaced.items():
                files[spelled.get(name.casefold(),name if gold else name.lower())]=digest
            value[key]=files
            if 'content_id' in value:value['content_id']=content.fingerprint(files)
            if 'source_files_verified' in value:value['source_files_verified']=originals
            originals=len(files)
            self.write(root/file,value);track(root/file,content.digest(root/file))
        self.emit('log',text=f'WePlay Online: {len(removed)} left out, {len(replaced)} replaced')

    def directory_list(self):
        crossplay=self.lobby_catalog()
        gold=bool(self.installed()) and self.is_gold()
        # Gold joins only crossplay lobbies; its own LAN games are not public.
        if gold and crossplay is None:raise ValueError('gold_single_player_only')
        if not install.package_metadata(self.package).get('game_directory',False):raise ValueError('directory_unavailable')
        from game_directory import configured,listing,server_time
        url=configured(self.state)
        if url is None:return {'connected':False,'games':[]}
        # Internet play is the public crossplay lobby only (owner, 2026-12-08):
        # a listing from an older release (an edition-only game) is shown but never joinable.
        rows=listing(url)
        # The window compares with this PC's clock, the rows expire by the directory's.
        ahead=int(time.time()-server_time())
        for row in rows:
            if 'expires_at' in row:row['expires_at']+=ahead
            row['crossplay']=crossplay is not None and row['content_id']==crossplay
            row['compatible']=row['crossplay']
        return {'connected':True,'games':rows}

    @verified_operation
    def directory_join(self,data):
        if self.is_gold():raise ValueError('gold_single_player_only')
        if not self.package_manifest().get('game_directory',False):raise ValueError('directory_unavailable')
        if not isinstance(data,dict) or set(data)!={'game_id','player_name','internet_consent'}:raise ValueError('request_invalid')
        if type(data['internet_consent']) is not int or data['internet_consent']!=1:raise ValueError('internet_consent_required')
        self.validate_lan({'player_name':data['player_name']});graphics.ensure_closed()
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        from game_directory import configured,join
        url=configured(self.state)
        if url is None:raise ValueError('directory_not_connected')
        root=self.game();allowed={self.network_id(root),*self.alternatives(root).values()}
        invitation=join(url,data['game_id'],allowed,root=self.package,
            cancel=lambda:self.progress('directory_join'),progress=self.progress)
        return self.play({'player_name':data['player_name']},internet={'invitation':invitation,
            'mode':'assisted','direct_endpoint':None,'publish_discord':False,'internet_consent':1})

    def check_start_memory(self):
        import memory_guard
        sample=memory_guard.require_game_headroom()
        if sample['host_commit_free']<4096*memory_guard.MIB:
            self.emit('warning',code='memory_commit_warning')
        elif sample['host_physical_free']<=1536*memory_guard.MIB:
            self.emit('warning',code='memory_physical_warning')

    @verified_operation
    def crossplay_play(self,request,*,host):
        manifest=self.package_manifest()
        if manifest.get('crossplay_mixed',False) is not True:raise ValueError('crossplay_unavailable')
        required=({'player_name','channel','history_edition','mode','direct_endpoint','internet_consent'}
                  if host else {'player_name','channel','internet_consent'})
        if type(host) is not bool or not isinstance(request,dict) or set(request)!=required:
            raise ValueError('request_invalid')
        if type(request['internet_consent']) is not int or request['internet_consent']!=1:
            raise ValueError('internet_consent_required')
        name=request['player_name']
        if (not isinstance(name,str) or not 1<=len(name)<=64 or any(not 32<=ord(c)<=126 for c in name)):
            raise ValueError('crossplay_configuration_invalid')
        if host and (type(request['history_edition']) is not int or request['history_edition'] not in (2,3)
                or request['mode'] not in ('assisted','direct')
                or (request['mode']=='direct')!=(request['direct_endpoint'] is not None)):
            raise ValueError('request_invalid')
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        root=self.game();self.progress('verify');self.verify_instance(root)
        import platform_standalone,crossplay_content,crossplay_session
        _,executable,_=platform_standalone.load(root)
        edition=crossplay_session.EXECUTABLE_EDITIONS.get(content.digest(executable))
        if (host and edition!=1) or (not host and edition not in (2,3)):
            raise ValueError('crossplay_edition_mismatch')
        catalog=crossplay_content.package_catalog(self.package,manifest)
        catalog.verify(root,edition)
        graphics.ensure_closed();self.check_start_memory()
        from internet_private_channel import PrivateChannel
        from internet_room import create,check_overlap,endpoint
        from crossplay_invitation import parse
        from crossplay_network import NetworkSession
        with PrivateChannel(request['channel'],cancel_check=lambda:self.progress('internet_connect')) as channel:
            invitation=channel.read()
            if (invitation is None)!=host:raise ValueError('crossplay_invitation_invalid')
            if host:
                if request['mode']=='direct':endpoint(request['direct_endpoint'])
                room=create(enumerate_interfaces(allow_empty=True, include_all=True),mode=request['mode'],direct_endpoint=request['direct_endpoint'])
            else:
                invite=parse(invitation)
                if invite.edition!=edition:raise ValueError('crossplay_edition_mismatch')
                check_overlap(invite.room,enumerate_interfaces(allow_empty=True, include_all=True))
            options=dict(name=name,consent=1,cancel_check=lambda:self.progress('internet_connect'),progress=self.progress)
            with self.graphics_startup(root) as startup,graphics.session_lock(root):
                owner=(NetworkSession.host(root,catalog,room=room,history=request['history_edition'],**options)
                       if host else NetworkSession.guest(root,catalog,invitation=invitation,**options))
                with owner:
                    return self.crossplay_game(root,catalog,owner,startup=startup,
                                               invitation_ready=channel.invitation_ready if host else None)

    def check_cancel(self):
        if self.cancel.exists():raise Cancelled('cancelled')

    def lobby_command(self):
        """Host waiting-room command from the launcher: start, or kick:<slot>."""
        path=graphics._plain(self.state/('lobby-'+self.operation))
        if not path.is_file() or path.is_symlink():return None
        try:raw=path.read_bytes()[:16]
        finally:path.unlink(missing_ok=True)
        text=raw.decode('ascii','replace').strip()
        return text if re.fullmatch('start|kick:[2-8]|late-join:(yes(:(lan|public))?|no)',text) else None

    @verified_operation
    def lobby_play(self,request,*,host):
        """Crossplay lobby for every edition, any host (docs/PUBLIC-CROSSPLAY-LOBBY.md).

        The host opens the waiting room and may publish it in the public
        directory; guests join through a private invitation or a directory row.
        Each Start launches one room; after the match the waiting room stays
        open for the next Start (reload of a save). Leave is the cancel request.
        """
        manifest=self.package_manifest()
        if manifest.get('crossplay_mixed',False) is not True:raise ValueError('crossplay_unavailable')
        import crossplay_lobby
        required=({'player_name','channel','map','mode','direct_endpoint','public_lobby','internet_consent','humans'} if host
                  else {'player_name','channel','game_id','internet_consent'})
        if type(host) is not bool or not isinstance(request,dict) or set(request)!=required:raise ValueError('request_invalid')
        if type(request['internet_consent']) is not int or request['internet_consent']!=1:
            raise ValueError('internet_consent_required')
        name=request['player_name']
        if not crossplay_lobby.valid_name(name):raise ValueError('crossplay_configuration_invalid')
        if host and (request['map'] not in crossplay_lobby.ROOM_MAPS or type(request['public_lobby']) is not bool
                or request['mode'] not in ('assisted','direct')
                or (request['mode']=='direct')!=(request['direct_endpoint'] is not None)):
            raise ValueError('request_invalid')
        if host and (type(request['humans']) is not int or not 2<=request['humans']<=max(crossplay_lobby.MAP_PLAYERS.values())):raise ValueError('request_invalid')
        if host and request['public_lobby'] and not manifest.get('game_directory',False):raise ValueError('directory_unavailable')
        if not host and request['game_id'] is not None and not isinstance(request['game_id'],str):raise ValueError('request_invalid')
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        root=self.game();self.progress('verify');self.verify_instance(root)
        import platform_standalone,crossplay_content,crossplay_session
        _,executable,_=platform_standalone.load(root)
        edition=crossplay_session.EXECUTABLE_EDITIONS.get(content.digest(executable))
        if edition not in crossplay_lobby.EDITIONS:raise ValueError('crossplay_edition_mismatch')
        catalog=crossplay_content.package_catalog(self.package,manifest)
        digest=catalog.verify(root,edition)
        graphics.ensure_closed();self.check_start_memory()
        from internet_private_channel import PrivateChannel
        from internet_room import create,check_overlap,endpoint
        from easytier_elevation import open_overlay
        from crossplay_lobby_service import LobbyService
        cancel=lambda:self.progress('internet_connect')
        with PrivateChannel(request['channel'],cancel_check=cancel) as channel, ExitStack() as resources:
            invitation=channel.read()
            if host or request['game_id'] is not None:
                if invitation is not None:raise ValueError('crossplay_invitation_invalid')
            elif invitation is None:raise ValueError('crossplay_invitation_invalid')
            if not host and request['game_id'] is not None:
                from game_directory import configured
                from crossplay_directory import join_lobby
                url=configured(self.state)
                if url is None:raise ValueError('directory_not_connected')
                invitation=join_lobby(url,request['game_id'],digest.hex(),root=self.package,
                    cancel=lambda:self.progress('directory_join'),progress=self.progress)
            interfaces=enumerate_interfaces(allow_empty=True,include_all=True)
            if host:
                if request['mode']=='direct':endpoint(request['direct_endpoint'])
                room=create(interfaces,mode=request['mode'],direct_endpoint=request['direct_endpoint'])
            else:
                room,control,lobby_content=crossplay_lobby.parse_invitation(invitation)
                if lobby_content!=digest:raise ValueError('crossplay_content_changed')
                check_overlap(room,interfaces)
            overlay=open_overlay(root,room,host=host,crossplay=True,cancel_check=cancel,progress=self.progress)
            resources.callback(overlay.close)
            overlay.start()
            emit=lambda event:self.emit('lobby',**event)
            listing=None
            if host:
                # Open seats: the room exists from the start; guests join into free seats until the room is full.
                owner=crossplay_lobby.LobbyHost(root,catalog,edition=edition,name=name,map_path=request['map'],overlay=overlay,seats=request['humans'])
                resources.callback(owner.close)
                if request['public_lobby']:
                    from crossplay_directory import LobbyListing,LobbyReporter
                    # Game id, host and map (owner decision 2026-12-20); a typed title comes from the launcher settings.
                    listing=LobbyListing(__import__('online_session').settings(self.state)[1],host=name,map_path=request['map']);listing.update(owner.roster.public())
                    reporter=None
                    try:
                        reporter=LobbyReporter(self.state,listing,digest.hex(),owner.invitation(),
                            self.read(self.app/'desktop-release.json',{}).get('version'),helper_root=self.package,
                            warn=lambda code:self.emit('warning',code=code))
                        # Confirm hosting access before the lobby is shown as public.
                        reporter.poll()
                    except (OSError,ValueError,http.client.HTTPException):
                        if reporter:reporter.close()
                        raise ValueError('directory_unavailable') from None
                    resources.callback(reporter.close)
                    reporter.start()
                channel.invitation_ready(owner.invitation())
                service=LobbyService(owner,host=True,emit=emit,commands=self.lobby_command,listing=listing)
            else:
                owner=crossplay_lobby.LobbyGuest(root,catalog,edition=edition,name=name,overlay=overlay,
                    control_token=control,content=digest)
                resources.callback(owner.close)
                service=LobbyService(owner,host=False,emit=emit)
            # Closed before the owner (LIFO): the service thread stops and joins first.
            resources.callback(service.close)
            service.start()
            self.operation_state('cancellable')
            rounds=0
            while True:
                binding,runtime=service.next_start(self.check_cancel)
                rounds+=1
                seat=SimpleNamespace(binding=binding,runtime=runtime,closed=False)
                attached=[False]
                def attach(game,seat=seat):
                    runtime.attach(game)
                    if not attached[0]:
                        attached[0]=True;service.launched(True)
                    return seat
                def check(seat=seat):
                    runtime.check()
                    if runtime.closed:raise ValueError('crossplay_service_closed')
                seat.attach,seat.check,seat.close=attach,check,lambda:None
                try:
                    # A History room member runs HistorySessionService, which holds this
                    # copy's LocalData/session.lock while the room runs; Gold has none.
                    lock=graphics.session_lock(root) if edition==1 else nullcontext()
                    with self.graphics_startup(root) as startup,lock:
                        self.crossplay_game(root,catalog,seat,startup=startup)
                except Cancelled:raise
                except (OSError,ValueError,RuntimeError) as error:
                    self.emit('warning',code=error_code(error))
                    if not attached[0]:
                        try:service.launched(False,'crossplay_launch_failed')
                        except ValueError:pass
                finally:
                    service.finished()
                if host:break  # open seats serve one match; the next match is a new lobby
                self.operation_state('cancellable')

    def crossplay_game(self,root,catalog,owner,*,invitation_ready=None,startup=None):
        import platform_standalone,memory_guard
        environment={k:v for k,v in os.environ.items() if not k.upper().startswith(('DXVK_','S7_','WEPLAY_'))}
        environment.update(DXVK_LOG_PATH=str(root/'LocalData'),DXVK_STATE_CACHE_PATH=str(root/'LocalData'))
        renderer=self.launch_renderer()
        policy=renderer[0] if renderer else 'dxvk'
        environment=choice.saved_launch_environment(root,environment,renderer=policy,
            renderer_package=renderer[1] if renderer else None)
        graphics_options=None
        if owner.binding.edition==1 and renderer is None:
            import gold_graphics
            graphics_options=gold_graphics.launch_options(root)
        game=observer=window=None;reported=False
        try:
            owner.check();self.progress('starting')
            game=platform_standalone.launch(root,environment=environment,arguments=choice.game_arguments(root,renderer=policy),
                graphics_options=graphics_options,crossplay=owner.binding,crossplay_catalog=catalog,
                on_initialized=owner.attach,renderer=renderer)
            self.tell_language(game)
            self.emit('game_started',pid=game.pid,invitation_run=None);reported=True;self.operation_state('live_game')
            window=launch_local.try_window_mode(root,game)
            _,executable,_=platform_standalone.load(root)
            observer=memory_guard.Sentinel(game,root/'LocalData/desktop-memory-summary.json',
                memory_guard.Probe(game,executable),
                warn=lambda level:self.emit('warning',code='memory_warning',level=level))
            observer.start()
            if invitation_ready:invitation_ready(owner.invitation())
            if startup is not None:startup.observe(game)
            code=game.wait(close=False);owner.runtime.check()
        except BaseException:
            # If a post-start UI/pipe observer fails, close only the room. Keep
            # the parent alive for the original game/disconnect and user exit.
            try:owner.close()
            finally:
                if game is not None and game.poll() is None:
                    if not reported:
                        self.emit('game_started',pid=game.pid,invitation_run=None);reported=True
                    self.emit('warning',code='crossplay_service_failed')
                    self.operation_state('live_game');game.wait(close=False)
            raise
        finally:
            if window:window.close()
            if observer:observer.close()
            if game:
                finished=game.poll();game.close()
                if reported and finished is not None:self.emit('game_finished',exit_code=finished)
            self.operation_state('cancellable')
        if code:raise RuntimeError('game_failed')
        return {'exit_code':code}

    def play_gold(self,request=None,*,internet=None,startup=None):
        if request is not None or internet is not None:raise ValueError('gold_single_player_only')
        manifest=self.package_manifest()
        # The in-game list's manifest and catalog are taken before the start: checked again after it, the package
        # proof of this operation has expired and a slow disk hashes the whole package while the menu waits.
        try:prepared=(manifest,self.lobby_catalog(manifest) if manifest.get('game_directory',False) is True else None)
        except (OSError,ValueError):prepared=None  # start_gold_lobby then reports the missing list as before
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        root=self.game();self.progress('verify');self.verify_instance(root)
        graphics.ensure_closed();self.check_start_memory();self.progress('starting')
        import gold_support,platform_standalone,memory_guard
        environment={k:v for k,v in os.environ.items() if not k.upper().startswith(('DXVK_','S7_','WEPLAY_'))}
        environment.update(DXVK_LOG_PATH=str(root/'LocalData'),DXVK_STATE_CACHE_PATH=str(root/'LocalData'))
        import gold_graphics
        renderer=self.launch_renderer()
        policy=renderer[0] if renderer else 'dxvk'
        with graphics.session_lock(root), ExitStack() as cleanup:
            cleanup.callback(self.operation_state,'cancellable')
            preferred=choice._load_choice(root)
            selected=self.default_choice(root,'dxvk',self.cached_graphics_probe(),preferred)
            if renderer is not None:
                selected['choice']=preferred['choice']
            if selected!=preferred:
                choice.save_choice(root,selected,renderer=policy)
            environment=choice.saved_launch_environment(root,environment,renderer=policy,
                renderer_package=renderer[1] if renderer else None)
            arguments=choice.game_arguments(root,renderer=policy)
            game=platform_standalone.launch(root,environment=environment,arguments=arguments,
                graphics_options=gold_graphics.launch_options(root) if renderer is None else None,renderer=renderer)
            cleanup.callback(game.close)
            window=launch_local.try_window_mode(root,game)
            if window:
                cleanup.callback(window.close)
            observer=memory_guard.Sentinel(game,root/'LocalData/desktop-memory-summary.json',
                memory_guard.Probe(game,root/gold_support.EXE),
                warn=lambda level:self.emit('warning',code='memory_warning',level=level))
            cleanup.callback(observer.close)
            observer.start();self.tell_language(game)
            self.emit('game_started',pid=game.pid,invitation_run=None);self.operation_state('live_game')
            late=[None]
            self.start_gold_lobby(root,game,cleanup,late,prepared)
            if startup is not None:startup.observe(game)
            code=game.wait(close=False)
        self.emit('game_finished',exit_code=code)
        if code:raise RuntimeError('game_failed')
        return Desktop.play_result(code,late[0])

    def panel_status(self):
        """The in-game panel of this launcher package understands the status line; an older game copy does not."""
        try:return self.installed()['package_id']==self.package_id()
        except (OSError,ValueError,TypeError,KeyError):return False

    def online_bridge(self,root,url,allowed,lan_rows=None,*,lan_start=False,problem=''):
        """The directory bridge of a running game: lobby list, session status line and the game's requests.

        problem: why there can be no list; the panel says that instead of \"the launcher is not running\"."""
        import online_session
        from ingame_directory import Bridge
        return Bridge(root,url,allowed,lan_rows=lan_rows,status=self.panel_status(),
            language=online_session.language(self.state),
            # After the player asked for a restart in the game the panel opens by itself on the main menu.
            auto_open=online_session.take_restart(self.state) and not lan_start,
            state=online_session.LAN_START if lan_start else online_session.FAILED if problem else online_session.IDLE,
            reason='' if lan_start else problem).start()

    @staticmethod
    def play_result(code,late):
        """The player asked in the game for a restart (a new lobby after a bound one): the launcher starts again."""
        result={'exit_code':code}
        if late is not None and late.restart:result['weplay_restart']=True
        return result

    def start_gold_lobby(self,root,game,cleanup,started=None,prepared=None):
        """Serve the in-game WePlay Online list of a plain Gold game and join the lobby the player picks there.

        The directory bridge writes the lobby snapshot into the game's LocalData and waits for the game's join
        request; LateJoin then joins (or opens) the lobby and hands the seat to the running game, which binds it
        without a restart. Its session state goes into the snapshot (the panel's status line); no window opens.
        Anything missing (no directory, no late-bind adapter) leaves a plain single-player Gold game."""
        manifest=prepared[0] if prepared else self.package_manifest()
        if manifest.get('game_directory',False) is not True:return None
        from game_directory import configured
        import platform_standalone
        try:
            url=configured(self.state)
            catalog=prepared[1] if prepared else self.lobby_catalog()
            lan=None
            late_bind=manifest.get('crossplay_mixed',False) is True and platform_standalone.late_bind_capable(root)
            # WePlay Online is always public: the in-game list holds public lobbies only (LAN is the game's own LAN menu).
            # Without the directory's address the panel still runs and says what is missing.
            if late_bind:
                # Everything the request reader needs is prepared before the list is shown: a list without a
                # reader takes clicks nobody answers.
                from crossplay_late_join import LateJoin,Steps
                self.allow_running_renderer()
                try:name=player_settings.load(root)
                except (OSError,ValueError):
                    # Unreadable local player settings: the default name; the panel reports a name the lobby cannot carry.
                    name=player_settings.DEFAULT_NAME
            bridge=self.online_bridge(root,url,{catalog} if catalog else set(),lan.rows if lan is not None else None,
                problem='' if url and catalog else 'files_changed' if url else 'directory_down')
            cleanup.callback(bridge.close)
            if late_bind:
                try:
                    late=LateJoin(self,root,game,bridge,name=name,steps=Steps(self,root,lan)).start()
                except BaseException:
                    bridge.close()  # no reader: no list either (the panel then says the launcher is not there)
                    raise
                cleanup.callback(late.close)
                if started is not None:started[0]=late
            return bridge
        except (OSError,ValueError):
            self.emit('warning',code='directory_unavailable')
            return None

    @verified_operation
    def play(self,request=None,*,internet=None,invitation_ready=None,shared_lan=False):
        """shared_lan: the launcher's LAN start (History): the game's own Multiplayer page with the coordinator all
        PCs of the network share, without Internet and without WePlay Online."""
        if request is not None:self.validate_lan(request)
        if shared_lan and (request is None or internet is not None):raise ValueError('request_invalid')
        root=self.game()
        if shared_lan and self.is_gold():raise ValueError('gold_single_player_only')
        # A room handoff left by an earlier game (its lobby attempt failed, or the launcher ended first) must not
        # reach this start: the plain game would take the dead room at its main menu and stop with a message.
        import crossplay_session
        crossplay_session.discard_handoff(root)
        # Every firewall rule this copy needs stands before any of its programs listens (no Windows prompt in the game).
        self.ensure_network(root)
        with self.graphics_startup(root) as startup:
            if self.is_gold():return self.play_gold(request,internet=internet,startup=startup)
            return self.play_history(root,request,internet=internet,invitation_ready=invitation_ready,startup=startup,
                                     shared_lan=shared_lan)

    def play_history(self,root,request,*,internet,invitation_ready,startup,shared_lan=False):
        directory_bridge=[None];lan_listener=[None]
        invitation_bridge=[None];late_join=[None]
        self.progress('verify')
        manifest=self.package_manifest()
        if self.installed()['package_id']!=self.package_id():raise ValueError('update_required')
        # The in-game list's flags and catalog are taken now, before the start: checked again after it, the package
        # proof of this operation has expired and a slow disk hashes the whole package while the menu waits (a
        # minute in the Windows Sandbox, chain lab 2026-12-17), so the list appeared late or never.
        directory_wanted=manifest.get('game_directory',False) is True
        # An unreadable catalog leaves the game without the list (a warning), as it did when this ran later.
        try:lobby_catalog=self.lobby_catalog(manifest) if directory_wanted else None
        except (OSError,ValueError):lobby_catalog=False
        # The binary/ABI checks and the game manifest check remain in place.
        # Files unchanged since their last full check are not re-read; the
        # launch modules' own compatibility.verify calls then reuse the record.
        verified_copy.verify(root,progress=self.verify_progress,record=self.verify_record(root))
        graphics.ensure_closed()
        import memory_guard
        def before():
            graphics.ensure_closed();self.check_start_memory();self.progress('starting')
        def monitor(game):
            observer=memory_guard.Sentinel(game,root/'LocalData/desktop-memory-summary.json',
                memory_guard.Probe(game,root/'Base/Bin/Settlers7R.exe'),
                warn=lambda level:self.emit('warning',code='memory_warning',level=level))
            try:observer.start()
            except BaseException:
                if game.poll() is None:game.terminate();game.wait(timeout=10)
                raise
            invitation_run=None
            if directory_wanted:
                from ingame_invitation import Bridge as InvitationBridge,configuration
                try:
                    mode,public_code=configuration(request,internet,self.state)
                    invitation_bridge[0]=InvitationBridge(root,mode,
                        lambda **value:self.emit('invitation_requested',**value),public_code=public_code).start()
                    invitation_run=invitation_bridge[0].nonce
                except (OSError,ValueError):self.emit('warning',code='invitation_unavailable')
            self.tell_language(game)
            self.emit('game_started',pid=game.pid,invitation_run=invitation_run)
            self.operation_state('live_game')
            if directory_wanted:
                from game_directory import configured
                try:
                    # A LAN start lists nothing; its bridge only tells the menus which start this is.
                    url=None if shared_lan else configured(self.state)
                    # Internet play is the crossplay lobby only: edition-only games are listed but not joinable.
                    catalog=lobby_catalog
                    allowed={catalog} if catalog else set()
                    problem='' if url and catalog else 'files_changed' if url else 'directory_down'
                    # WePlay Online is always public: no LAN rows in the in-game list.
                    directory_bridge[0]=self.online_bridge(root,url,allowed,
                        lan_listener[0].rows if lan_listener[0] is not None else None,lan_start=shared_lan,problem=problem)
                except (OSError,ValueError):self.emit('warning',code='directory_unavailable')
            desktop=self
            if (directory_bridge[0] is not None and request is not None and internet is None
                    and not shared_lan and manifest.get('crossplay_mixed',False) is True
                    and __import__('platform_standalone').late_bind_capable(root)):
                # A plain History game joins a lobby chosen in the in-game list without a restart.
                from crossplay_late_join import LateJoin
                from crossplay_late_join import Steps
                self.allow_running_renderer()
                late_join[0]=LateJoin(self,root,game,directory_bridge[0],name=request['player_name'],
                                      steps=Steps(self,root,lan_listener[0])).start()
            class GameObserver:
                def close(self):
                    try:observer.close()
                    finally:
                        try:
                            if late_join[0] is not None:late_join[0].close()
                        finally:
                            try:
                                if invitation_bridge[0] is not None:invitation_bridge[0].close()
                            finally:
                                try:
                                    if directory_bridge[0] is not None:directory_bridge[0].close()
                                finally:
                                  try:
                                    if lan_listener[0] is not None:lan_listener[0].close()
                                  finally:
                                    if internet is not None:desktop.emit('game_finished',exit_code=game.poll())
            return GameObserver()
        # Repair saved monitor selections after a real hotplug, before launch.
        probe=self.cached_graphics_probe()
        if request is None or internet is not None:mode=self.renderer(root,'dxvk')
        else:
            discovery_port=self.lan_discovery_port()
            self.align_lan(request,discovery_port=discovery_port,shared=shared_lan);mode=choice._renderer(root,{})[0]
        renderer=self.launch_renderer()
        with graphics.session_lock(root):
            preferred=choice._load_choice(root)
            selected=self.default_choice(root,mode,probe,preferred)
            if renderer is not None:selected['choice']=preferred['choice']
            choice.save_choice(root,selected,renderer=renderer[0] if renderer else 'dxvk')
        if request is None:
            args=SimpleNamespace(bundle=str(root),dotnet=str(root/'Runtime/dotnet/dotnet.exe'),
                server=str(root/'Server/S7Patcher.dll'),local_connect_probe=True,local_session_display_probe=False,
                launch_game=True,saved_graphics=True,before_game=before,game_monitor=monitor,
                game_startup=startup.observe,renderer=renderer)
            code=launch_local.run(args)
        elif internet is not None:
            import launch_internet
            def room_ready(invitation):
                if invitation_ready:invitation_ready(invitation)
            def observe(interface,coordinator,expected,*,room_invitation):
                public=internet.get('public_lobby',internet.get('publish_discord',False))
                if not public:return None
                if internet.get('publish_discord',False):from discord_directory import Reporter
                else:from public_directory import PublicReporter as Reporter
                reporter=None
                try:
                    extra={}
                    if self.package_manifest().get('game_directory',False):
                        if not room_invitation:raise ValueError('directory_unavailable')
                        extra=dict(room_invitation=room_invitation,version=self.read(self.app/'desktop-release.json',{}).get('version'),helper_root=self.package)
                    reporter=Reporter(self.state,interface,coordinator,expected,
                        warn=lambda code:self.emit('warning',code=code),**extra)
                    # Confirm hosting access before starting S7. A failed
                    # registration must not silently open an unlisted game.
                    reporter.poll()
                    return reporter.start()
                except (OSError,ValueError,http.client.HTTPException):
                    if reporter:reporter.close()
                    raise ValueError('discord_not_connected' if internet.get('publish_discord',False) else 'directory_unavailable') from None
            code=launch_internet.run(SimpleNamespace(bundle=root,check_only=False,saved_graphics=True,renderer=renderer,
                player_name=request['player_name'],progress=self.progress,
                warn=lambda code:self.emit('warning',code=code),
                cancel_check=lambda:self.progress('internet_connect'),before_game=before,game_monitor=monitor,
                game_startup=startup.observe,
                switch_requested=lambda:directory_bridge[0] is not None and directory_bridge[0].pending is not None,
                public_observer=observe,**internet),
                invitation_ready=room_ready,
                policy_ready=lambda mode:self.emit('internet_policy',mode=mode))
        else:
            def lan_variants(interface,coordinator,expected):
                # "Play on LAN": the Map Forge variants of every PC of the group (lan_rules.py).
                from crossplay_session import profile_directory
                from lan_control import request as control,validate_peers
                from lan_rules import LanRules
                try:profile=profile_directory(root,2)
                except (OSError,ValueError):return None
                return LanRules(profile,interface.address,lambda:validate_peers(control(coordinator,interface.address,'peers',
                    expected=expected),interface.address,coordinator,expected)).start()
            code=launch_auto_lan.run(SimpleNamespace(bundle=root,check_only=False,saved_graphics=True,renderer=renderer,
                player_name=request['player_name'],discovery_port=discovery_port,progress=self.progress,
                public_observer=lan_variants if shared_lan else None,
                cancel_check=lambda:self.progress('lan_search'),before_game=before,game_monitor=monitor,
                game_startup=startup.observe),picker=None if shared_lan else own_lan_hub(request['player_name']))
        self.emit('game_finished',exit_code=code)
        self.operation_state('cancellable')
        if code:raise RuntimeError('game_failed')
        if directory_bridge[0] is not None and directory_bridge[0].pending:
            # The previous transport is already closed. A fresh UI consent is
            # required before connecting to the newly selected host's room.
            self.emit('directory_switch',game_id=directory_bridge[0].pending)
            return {'exit_code':code,'directory_game_id':directory_bridge[0].pending}
        return Desktop.play_result(code,late_join[0])

    def verify(self):
        # Requested by the player: read every byte again.
        self.progress('verify');root=self.game();self.verify_instance(root,full=True)
        return {'verified':True,'online_files_differ':not self.online_files_accepted(root)}

    def configure_firewall(self):
        if self.is_gold():
            import platform_standalone
            import windows_system
            self.verify_instance(self.game());platform_standalone.configure(self.game())
            try:
                level=windows_system.capability(None,'network_rules')
                if level>=3:self.lan_rules(self.game(),level)
            except (OSError,ValueError,subprocess.TimeoutExpired):raise ValueError('permissionFailed')
            self.remember_network_setup(True)
            return {'configured':True}
        import windows_system
        self.package_manifest()
        root=self.game();content.verify(root)
        try:self.lan_rules(root)
        except (OSError,ValueError,subprocess.TimeoutExpired):raise ValueError('permissionFailed')
        self.remember_network_setup(True)
        return {'configured':True}

    def proven_files(self,root):
        """Files of this copy that are unchanged since its last check (size, time, file ID): not read again before
        they are deleted. An unreadable list or record means that every file is read."""
        try:
            gold=root/'gold-install.json'
            files=(self.read(gold) if gold.is_file() else content.load(root/'compatibility.json'))['files']
            return verified_copy.proven(root,self.verify_record(root),files) if isinstance(files,dict) else {}
        except (OSError,ValueError,KeyError,TypeError):return {}

    def cleanup_instance(self,container,name,elevate=None,prepared=False):
        """elevate: whether Windows may ask the player for permission. False: never. True: he was told before; if he
        refuses, the copy stays as it is. None (uninstall): the files go in any case. So do those of a copy that was only
        prepared: it never got network rules, and nobody would understand a question about it."""
        root=self.instance(container,name)
        record=self.read(root/'desktop-files.json')
        if not record or set(record)!={'format','owner','files'} or record['owner']!=self.owner or record['format']!=FORMAT:
            raise ValueError('ownership_invalid')
        files=record['files']
        if not isinstance(files,dict) or len(files)>30000:raise ValueError('ownership_invalid')
        validated=[]
        for relative,digest in files.items():
            if (not isinstance(relative,str) or '\\' in relative or ':' in relative or
                    Path(relative).is_absolute() or '..' in Path(relative).parts or
                    (Path(relative).parts and Path(relative).parts[0].casefold()=='localdata') or not isinstance(digest,str) or
                    not re.fullmatch('[0-9a-f]{64}',digest)):
                raise ValueError('ownership_invalid')
            path=graphics._plain(root/relative)
            if not path.is_relative_to(root):raise ValueError('ownership_invalid')
            if relative not in ('desktop-owner.json',):validated.append((path,digest,relative.lower()))
        # Runtime/hub processes may survive their owner's game intentionally.
        import windows_system
        try:paths=windows_system.process_paths()
        except (OSError,ValueError,subprocess.TimeoutExpired):raise ValueError('managed_copy_busy')
        if any(p and Path(p).is_relative_to(root) for p in paths):raise ValueError('managed_copy_busy')
        marker=self.read(root/'LocalData/desktop-firewall.json')
        if elevate is False and marker is not None and not windows_system.elevated():raise ValueError('cleanup_permission')
        # The Windows network filters name this copy's EXE; nothing else would ever remove them.
        import platform_standalone
        try:
            if platform_standalone.enabled(root):platform_standalone.configure(root,'remove',**({} if elevate is not False else {'elevate':False}))
        except (OSError,ValueError,RuntimeError,subprocess.SubprocessError) as error:
            refused=str(error)=='cleanup_permission' or getattr(error,'winerror',None)==1223  # ERROR_CANCELLED: the player said no
            if refused and elevate is not None and not prepared:raise ValueError('cleanup_permission') from error
            self.emit('warning',code='cleanup_deferred')
        if marker is not None:
            if self.lan_rules_marker(root) is None:raise ValueError('ownership_invalid')
            # Use the current app's helper, including cleanup of legacy copies.
            # Never execute an old script from a user-writable previous game copy.
            try:windows_system.lan_firewall(root,remove=True)
            except (OSError,ValueError,subprocess.TimeoutExpired):raise ValueError('firewall_remove_failed')
        kept=0
        owned_folders=set()
        proven=self.proven_files(root)
        for index,(path,digest,relative) in enumerate(validated):
            self.progress('cleanup',index,len(validated))
            if path.is_file():
                if proven.get(relative)==digest or content.digest(path)==digest:path.unlink()
                else:kept+=1
            owned_folders.update(parent for parent in path.parents if parent!=root and parent.is_relative_to(root))
        # Prune only directories covered by the owned inventory. Empty
        # personal folders outside it are just as much user data as files.
        for directory in sorted(owned_folders,key=lambda p:len(p.parts),reverse=True):
            try:graphics._plain(directory).rmdir()
            except OSError:pass
        return {'kept_modified':kept}

    def retire_old_copies(self):
        value=self.installed()
        if not value or not value['previous']:return {'cleaned':0}
        try:
            graphics.ensure_closed()
            self.package_manifest()
            # A GUI-only update can reuse its active game. Verify that copy
            # before reclaiming old versions; do not allocate another copy.
            if value['package_id']!=self.package_id():return {'cleaned':0}
            self.verify_instance(self.game())
            self.finalizing=True
            return self.clean_old(automatic=True)
        except (OSError,ValueError,subprocess.TimeoutExpired):
            self.emit('warning',code='cleanup_deferred')
            return {'cleaned':0}

    def clean_old(self,automatic=False):
        graphics.ensure_closed();self.recover_publication();self.cleanup_preparations();value=self.installed()
        if not value:return {'cleaned':0}
        count=0;pending=[];permission=0
        active=self.instance(value['container'],value['current'])
        for index,reference in enumerate(value['previous']):
            place=self.old_copy(reference)
            if place!='present':
                if place=='away':pending.append(reference)
                continue
            try:
                root=self.instance(reference['container'],reference['instance'])
                if active.is_relative_to(root):raise ValueError('ownership_invalid')
                self.progress('cleanup');self.cleanup_instance(reference['container'],reference['instance'],elevate=not automatic);count+=1
            except (OSError,ValueError,subprocess.TimeoutExpired) as error:
                pending.append(reference);permission+=str(error)=='cleanup_permission'
                if not automatic:
                    value['previous']=[*pending,*value['previous'][index+1:]]
                    self.write(self.state/'installation.json',value)
                    raise
        value['previous']=pending;self.write(self.state/'installation.json',value)
        # Only the permission is missing: the launcher explains it and asks, nothing waits for a Windows window here.
        if len(pending)>permission:self.emit('warning',code='cleanup_deferred')
        return {'cleaned':count,**({'remaining':len(pending)} if pending else {}),**({'permission':permission} if permission else {})}

    def uninstall(self):
        graphics.ensure_closed();value=self.installed()
        if value:
            # The current copy goes last: if an older one is still in use, the game keeps working.
            references=[*(item for item in value['previous'] if self.old_copy(item)=='present'),
                        {'container':value['container'],'instance':value['current']}]
            for reference in references:self.cleanup_instance(reference['container'],reference['instance'])
            self.write(self.state/'retained-profile.json',{'container':value['container'],'instance':value['current']})
            graphics._plain(self.state/'installation.json').unlink()
        result={'personal_data_kept':True}
        kept=self.read(self.state/'retained-profile.json')
        if isinstance(kept,dict) and isinstance(kept.get('container'),str) and isinstance(kept.get('instance'),str):
            saves=Path(kept['container'])/kept['instance']/'LocalData'
            if saves.is_dir():result['saves']=str(saves)
        return result

    def diagnostics(self):
        collection={}
        def section(name, read, fallback=None):
            try:
                value=read()
                collection[name]='ok' if value is not None else 'not_available'
                return value if value is not None else fallback
            except (OSError,ValueError,RuntimeError,TypeError,KeyError):
                collection[name]='unreadable'
                return fallback
        installed=section('installation',self.installed)
        root=section('game_copy',lambda:self.game() if installed else None)
        mode=installed['renderer_policy'] if installed else None
        def read_probe():
            value=self.read(self.state/'graphics-probe.json',limit=65536)
            return self.validate_probe(value) if value is not None else None
        probe=section('graphics_probe',read_probe,{'devices':[],'failure':None})
        def diagnostic_display():
            if root is None:
                return None
            def size(selected):
                value = display.validate(selected.get('display')) if selected is not None else None
                return {key:value[key] for key in ('mode','width','height')} if value is not None else None
            backup = desktop_settings.graphics_backup(self,root)
            return {
                'selected': size(choice._load_choice(root)),
                'last_confirmed': size(backup[1]['choice']) if backup and backup[0] else None,
            }
        display_summary=section('display_preferences',diagnostic_display)
        game_load=section('game_load',lambda:last_game_load(root,gold=self.is_gold()) if root else None)
        def read_issues():
            if root is None:return None
            profile=root/'LocalData/ProfileRoot'/('Profiles' if self.is_gold() else 'THE SETTLERS 7 - History Edition')
            return recent_game_issues(graphics._plain(profile))
        issues=section('game_issues',read_issues)
        def read_online_files():
            differences=self.online_file_differences(root) if root else None
            # A few names are enough to find the cause; the counts say whether there are more.
            return {kind:{'count':len(names),'names':[name[:160] for name in names[:20]]}
                    for kind,names in differences.items()} if differences is not None else None
        online_files=section('online_files',read_online_files)
        environment=section('environment',lambda:self.environment_report(root))
        raw=section('memory',lambda:self.read(root/'LocalData/desktop-memory-summary.json',limit=4096)
                    if root else None,{})
        if not isinstance(raw,dict) or raw.get('format','s7-memory-summary-v1')!='s7-memory-summary-v1':
            collection['memory']='unreadable'
            raw={}
        fields=('samples','max_pressure','peak_private_mib','min_free_mib','min_largest_mib','monitor_failed',
                'recovery_required','min_host_physical_free_mib','min_host_commit_free_mib')
        summary={key:raw[key] for key in fields if key in raw and
                 (raw[key] is None or type(raw[key]) in (bool,int) and 0<=raw[key]<=2**63-1)}
        if summary.get('monitor_failed') is True:
            for key,allowed in (
                    ('failure_stage',('measure','persist','poll')),
                    ('failure_kind',('scan_timeout','os_error','internal_error'))):
                if raw.get(key) in allowed:
                    summary[key]=raw[key]
            code=raw.get('failure_code')
            if type(code) is int and 0<=code<=0xffffffff:
                summary['failure_code']=code
        release=section('release',lambda:self.read(self.app/'desktop-release.json',limit=65536),{})
        if not isinstance(release,dict):
            collection['release']='unreadable'
            release={}
        version=release.get('version','unknown')
        if not isinstance(version,str) or not re.fullmatch('[0-9A-Za-z.+-]{1,64}',version):version='unknown'
        source=release.get('source_commit')
        if not isinstance(source,str) or not re.fullmatch('[0-9a-f]{40}',source):source=None
        revision=release.get('network_revision')
        if type(revision) is not int or not 0<=revision<=100000:revision=None
        neo=release.get('neo_wire_revision')
        if type(neo) is not int or not 0<=neo<=100000:neo=None
        from game_directory import NETWORK_REVISION
        try:
            last_lan=self.read(self.state/'lan-start.json',{},limit=1024)
            last_lan=last_lan.get('code') if isinstance(last_lan,dict) else None
            if not isinstance(last_lan,str) or not re.fullmatch('[a-z_]{1,64}',last_lan):last_lan=None
        except (OSError,ValueError):last_lan=None
        report={'format':'s7-desktop-diagnostics-v1','release':version,'source_commit':source,
                'release_metadata_network_revision':revision,'content_contract':content.NETWORK_FORMAT,
                'directory_protocol_revision':NETWORK_REVISION,'neo_wire_revision':neo,
                'game_bits':32,'renderer':mode,
                'graphics_devices':probe['devices'],'probe_status':probe['failure'],
                'display_preferences':display_summary,
                'last_lan_start':last_lan,'lan_discovery_port':self.lan_discovery_port(),
                'memory_summary':summary,
                'last_game_load':game_load,
                'recent_game_issues':issues,'environment':environment,'online_files':online_files,
                'collection_status':collection,
                'known_lan_desync_resolved':False}
        if (self.state/desktop_settings.NAME).exists() or (self.state/desktop_settings.DETACH).exists():
            status=self.recovery_status()
            report['recovery']={name:status[name] for name in ('pending','recoverable','can_detach','conflicts')}
        return report

    def environment_report(self,root):
        """Facts support otherwise has to ask for; each probe fails on its own."""
        version=getattr(sys,'getwindowsversion',None)
        value={'windows_build':version().build if version else None}
        probes=[('filter_service',filter_service),('security_products',security_products)]
        if root is not None:
            probes+=[('install_location',lambda:install_location(root)),('network_isolation',lambda:isolation_check(root))]
        for name,probe in probes:
            try:value[name]=probe()
            except (OSError,ValueError,RuntimeError,subprocess.TimeoutExpired,AttributeError):value[name]='unreadable'
        return value

    def support_bundle(self):
        """Write recent support files to State/support-bundle.zip for the launcher.

        The launcher adds its own diagnostic report and copies the archive to
        the place the user chose. Game files are only read, never changed.
        """
        import zipfile
        target=self.state/SUPPORT_BUNDLE
        entries,skipped,profile_status=[],[],'not_available'
        local,local_status=[],'not_available'
        try:
            if self.installed():
                root=self.game()
                profile=graphics._plain(root/'LocalData/ProfileRoot'/('Profiles' if self.is_gold() else 'THE SETTLERS 7 - History Edition'))
                if profile.is_dir():
                    entries,skipped=collect_support_files(profile)
                    profile_status='ok'
                try:
                    local=collect_local_diagnostics(root,profile if profile.is_dir() else None)
                    local_status='ok'
                except (OSError,ValueError,RuntimeError,ImportError):
                    local_status='unreadable'
        except (OSError,ValueError,RuntimeError):
            profile_status='unreadable'
        entries=entries+local
        manifest={'format':'s7-support-bundle-v1','profile':profile_status,'weplay_diagnostics':local_status,
                  'max_age_days':SUPPORT_MAX_AGE//86400,'skipped':skipped,
                  'files':[{'name':name,'bytes':len(data),
                            'modified_utc':time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime(mtime))}
                           for name,data,mtime in entries]}
        temporary=self.state/('support-bundle-'+uuid.uuid4().hex+'.tmp')
        try:
            with zipfile.ZipFile(temporary,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as archive:
                archive.writestr('support-manifest.json',json.dumps(manifest,indent=2))
                for name,data,mtime in entries:
                    stamp=time.localtime(max(mtime,315532800))[:6]
                    archive.writestr(zipfile.ZipInfo(name if name.startswith('weplay/') else 'game/'+name,stamp),data,zipfile.ZIP_DEFLATED)
            os.replace(temporary,target)
        finally:
            if temporary.exists():temporary.unlink()
        return {'path':str(target),'files':len(entries),'skipped':len(skipped),'profile':profile_status}

    def reset_installation(self):
        """Explicit GUI recovery: preserve unknown metadata and every game file."""
        graphics.ensure_closed()
        path=graphics._plain(self.state/'installation.json')
        if path.exists():
            before=graphics._read(path,4*1024*1024)
            backup=graphics._plain(self.state/('installation-recovery-'+uuid.uuid4().hex+'.json'))
            graphics.atomic_write(backup,before,self.state)
            if graphics._read(path,4*1024*1024)!=before:raise ValueError('operation_busy')
            self.retain_profile(before)
            path.unlink()
        return self.snapshot()

    def migrate_record(self):
        """Publish a validated legacy record; preserve the original for recovery."""
        graphics.ensure_closed()
        path=self.state/'installation.json';before=graphics._read(path,4*1024*1024)
        value=self.installed()
        if value is None:raise ValueError('not_installed')
        if self.read(path)['format']!=INSTALL_FORMAT:
            backup=self.state/('installation-v1-backup-'+uuid.uuid4().hex+'.json')
            graphics.atomic_write(backup,before,self.state)
            if graphics._read(path,4*1024*1024)!=before:raise ValueError('operation_busy')
            self.write(path,value)
        return self.snapshot()


def dispatch(desktop,request):
    # These read-only/UI requests must not create a game verification scope or
    # enter publication/settings recovery. Their callers need no game object.
    if isinstance(request,dict) and set(request)=={'format','action','data'} and request['format']==REQUEST:
        if request['action']=='update-channel':return desktop.change_update_channel(request['data'])
        if request['action']=='game-language-save' and isinstance(request['data'],dict) and set(request['data'])=={'language'} \
                and isinstance(request['data']['language'],str):
            return desktop.game_languages(request['data']['language'])
        if request['data']=={}:
            if request['action']=='update-check':return desktop.check_updates()
            if request['action']=='update-versions':return desktop.list_update_versions()
            if request['action']=='directory-list':return desktop.directory_list()
            if request['action']=='recovery-status':return desktop.recovery_status()
            if request['action']=='diagnostics':return desktop.diagnostics()
            if request['action']=='remaster-status':return desktop.remaster_data_state()
            if request['action']=='game-language':return desktop.game_languages()
            if request['action']=='support-bundle':return desktop.support_bundle()
    with desktop.verification():
        desktop.operation_state('cancellable')
        try:return _dispatch(desktop,request)
        finally:desktop.operation_state('idle')


def recover_or_continue(desktop):
    """Undo what an interrupted game start left. False: it stays, and only a repair helps."""
    try:
        desktop.recover_launch_renderer()
        return True
    except (OSError,ValueError,RuntimeError,KeyError) as error:
        if error_code(error) in ('game_running','operation_busy'):raise
        desktop.emit('warning',code='renderer_recovery_failed')
        return False


def _dispatch(desktop,request):
    if not isinstance(request,dict) or set(request)!={'format','action','data'} or request['format']!=REQUEST:
        raise ValueError('request_invalid')
    action,data=request['action'],request['data']
    if not isinstance(data,dict):raise ValueError('request_invalid')
    # The signed-release network check never needs a game-operation lock.
    if action=='update-check' and not data:return desktop.check_updates()
    if action=='update-versions' and not data:return desktop.list_update_versions()
    # This is an untrusted display hint only. Admission still recovers and
    # fully verifies under the mutation lock. No journal writes in this path.
    if action=='directory-list' and not data:return desktop.directory_list()
    if action=='recovery-resolve':
        with desktop.lock():return desktop.resolve_recovery(data)
    if action=='update-install':
        # A faulty release must stay replaceable even when its own recovery fails: what an interrupted operation left is
        # put in order if that works, and otherwise stays in place for the new version.
        with desktop.lock():
            for name,recover in (('installation-transaction.json',desktop.recover_publication),
                                 (desktop_settings.NAME,desktop.recover_settings)):
                if (desktop.state/desktop_settings.DETACH).exists() or not (desktop.state/name).exists():continue
                try:recover()
                except (OSError,ValueError,RuntimeError,KeyError) as error:
                    if error_code(error) in ('game_running','operation_busy'):raise
            recover_or_continue(desktop)
            return desktop.install_update(data)
    if (desktop.state/desktop_settings.DETACH).exists():raise ValueError('preferences_invalid')
    if (desktop.state/'installation-transaction.json').exists():
        desktop.operation_state('critical')
        with desktop.lock():desktop.recover_publication()
        desktop.operation_state('cancellable')
    if (desktop.state/desktop_settings.NAME).exists():
        with desktop.lock():desktop.recover_settings()
    if action=='snapshot' and not data:
        # Opening S7Launcher.exe directly must adopt a portable export just as
        # its CMD starter does. Never send an unbound export to source setup.
        root=desktop.app.parent
        if (root/'standalone.json').exists() or (root/'EXPORT-INCOMPLETE.txt').exists():
            import standalone
            try:
                if (root/'EXPORT-INCOMPLETE.txt').exists():raise ValueError('incomplete export')
                desktop.operation_state('critical')
                standalone.bind(root)
                desktop.operation_state('cancellable')
            except (OSError,ValueError,RuntimeError) as error:
                raise ValueError('standalone_invalid') from error
        previous=desktop.installed()
        recovered=True
        if previous and any((desktop.game()/name).exists() for name in (graphics.RENDERER_JOURNAL,'LocalData/on12-renderer.json')):
            with desktop.lock():recovered=recover_or_continue(desktop)
        result=desktop.snapshot()
        if not recovered:result['needs_repair']=True
        return result
    if action=='detect' and not data:
        desktop.progress('source')
        previous=desktop.installed()
        package=desktop.package_manifest();supported=package.get('steam_history',False)
        sources=[]
        if previous:
            try:
                if desktop.is_gold():
                    import gold_support
                    gold_support.inspect(desktop.package,desktop.game(),managed=True)
                else:install.repair_source(desktop.game(),steam_supported=supported,tools=desktop.package/'Tools')
                sources.append({'path':str(desktop.game()),'name':'WePlay'})
            except (OSError,ValueError,KeyError):pass
        if sources:return {'sources':sources}
        locations=([Path(previous['source'])] if previous and previous['source'] else [])+game_detection.candidates()
        return {'sources':sources+game_detection.detect(locations,steam_supported=supported,
            gold_package=desktop.package if package.get('gold_standalone',False) else None)}
    with desktop.lock():
        # What replaces or removes this game copy must work on a copy that cannot be put in order any more.
        if action in ('install','repair','uninstall','reset-installation','cleanup','cleanup-automatic',
                      'diagnostics','migrate-record'):recover_or_continue(desktop)
        else:desktop.recover_launch_renderer()
        if action=='firewall' and not data:return desktop.configure_firewall()
        if action in ('install','repair') and set(data)<= {'source','container','prepare_network'}:
            previous=desktop.installed()
            source=data.get('source') or (str(desktop.game()) if previous else None)
            if not isinstance(source,str) or not source:raise ValueError('source_missing')
            container=data.get('container')
            if container is not None and not isinstance(container,str):raise ValueError('request_invalid')
            if 'prepare_network' in data:
                if type(data['prepare_network']) is not bool:raise ValueError('request_invalid')
                return desktop.install_game(source,container,prepare_network=data['prepare_network'])
            return desktop.install_game(source,container)
        if action=='save':return desktop.save_settings(data)
        if action=='restore-graphics' and not data:return desktop.restore_graphics(desktop.game())
        if action=='remaster-build' and set(data)=={'again'} and type(data['again']) is bool:return desktop.make_remaster_data(data['again'])
        if action=='remaster-delete' and not data:return desktop.delete_remaster_data()
        if action in ('play','lan-play','lan-shared-play') and data.get('without_remaster') is True:
            data={name:value for name,value in data.items() if name!='without_remaster'};desktop.without_remaster=True
        if action=='play' and not data:return desktop.play()
        if action=='lan-list' and not data:return desktop.lan_list()
        if action=='lan-port':return desktop.save_lan_discovery_port(data)
        if action in ('lan-play','lan-shared-play'):
            try:result=desktop.play(data,shared_lan=True) if action=='lan-shared-play' else desktop.play(data)
            except (OSError,ValueError,RuntimeError,http.client.HTTPException,subprocess.TimeoutExpired) as error:
                desktop.remember_lan_start(error_code(error))
                raise
            desktop.remember_lan_start('ok')
            return result
        if action in ('internet-create','internet-join'):return desktop.internet_play(data,host=action=='internet-create')
        if action in ('crossplay-create','crossplay-join'):return desktop.crossplay_play(data,host=action=='crossplay-create')
        if action in ('lobby-create','lobby-join'):return desktop.lobby_play(data,host=action=='lobby-create')
        if action=='discord-connect':return desktop.connect_discord(data)
        if action=='discord-disconnect' and not data:return desktop.disconnect_discord()
        if action=='directory-connect':return desktop.directory_connect(data)
        if action=='directory-join':return desktop.directory_join(data)
        if action=='probe' and not data:return desktop.probe(refresh=True)
        if action=='verify' and not data:return desktop.verify()
        if action=='cleanup' and not data:return desktop.clean_old()
        if action=='cleanup-automatic' and not data:return desktop.retire_old_copies()
        if action=='uninstall' and not data:return desktop.uninstall()
        if action=='diagnostics' and not data:return desktop.diagnostics()
        if action=='reset-installation' and not data:return desktop.reset_installation()
        if action=='migrate-record' and not data:return desktop.migrate_record()
        raise ValueError('request_invalid')


def error_code(error):
    if isinstance(error,GameRunningError):
        return 'game_running'
    if isinstance(error,content.InventoryMismatch):
        return 'game_copy_changed'
    if isinstance(error,display.DisplayGpuMismatch):
        return 'graphicsDisplayGpuMismatch'
    if isinstance(error,display.DisplayUnavailable):
        return 'graphicsDisplayUnavailable'
    if isinstance(error,NativeStartupError) and error.native_start_stage==11:
        return 'network_isolation_failed'
    code=getattr(error,'code','')
    if isinstance(code,str) and re.fullmatch(r'(directory|update|discord|internet)_[a-z_]{1,48}',code):
        return code
    if getattr(error,'code',None) in ('lan_unreachable','lan_version','lan_multiple','lan_full','lan_changing',
                                    'memory_commit_low','memory_status_failed','source_steam_unsupported',
                                    'source_gold_adapter_unavailable','network_isolation_cloud_path',
                                    'network_isolation_unavailable','network_helper_blocked','map_builder_blocked'):
        return error.code
    if isinstance(error,ProfileFileError):return 'profile_file_unreadable'
    if disk_full(error):return 'disk_low'
    # The text of a Windows error names a file, and a folder called "LAN" says nothing about the reason.
    text=(error.strerror or '') if isinstance(error,OSError) and error.errno is not None else str(error)
    known={'request_invalid','not_installed','installation_invalid','package_invalid','operation_busy','cleanup_required',
        'renderer_unsupported','renderer_payload_invalid','destination_invalid','destination_too_long','preferences_invalid','recovery_changed','quality_invalid','quality_ini_invalid','standalone_invalid',
        'reshade_download_timeout','reshade_download_failed','reshade_download_invalid','reshade_preparation_changed',
        'reshade_layer_path_unavailable',
        'quality_ini_changed','lobby_gone','version_mismatch','network_changed','ownership_invalid',
        'managed_copy_busy','source_missing','game_failed','cancelled','probe_invalid','update_required','firewall_remove_failed','internet_consent_required',
                'lan_discovery_port_busy','lan_discovery_port_invalid','lan_discovery_socket_failed','lan_coordinator_start_failed','lan_coordinator_timeout','lan_coordinator_stopped','lan_discovery_timeout',
                'settings_saved_refresh_failed','graphics_start_reverted','platform_isolation_required','gold_single_player_only','gold_game_settings',
                'gold_graphics_invalid','gold_maximum_unavailable','gold_dxvk_required',
                'crossplay_unavailable','crossplay_configuration_invalid','crossplay_edition_mismatch',
                'crossplay_invitation_invalid','crossplay_content_changed','crossplay_service_failed'}
    known.update(('discord_unavailable','discord_not_connected','update_unavailable','update_parent_invalid','permissionFailed'))
    known.update(('directory_unavailable','directory_not_connected','directory_invalid','directory_join_failed','directory_join_unavailable','directory_code_invalid'))
    known.update(('cleanup_permission','disk_low','on12_start_failed','on12_display_required','on12_resolution_unsupported','on12_high_quality_required','directory_full',
        'crossplay_start_failed','crossplay_launch_failed',
        *('crossplay_lobby_'+name for name in ('failed','busy','kicked','closed','refused','lost','invalid','full','started',
                                              'editions','name_taken','version'))))
    known.update(('native_graphics_invalid','native_graphics_unavailable','native_graphics_renderer_required',
        'native_graphics_effect_conflict','native_graphics_high_quality_required','native_graphics_payload_invalid',
        'native_graphics_payload_changed','native_graphics_display_required','native_graphics_resolution_invalid',
        'native_graphics_resolution_limit'))
    if text in known:return text
    if '1 GiB zusaetzlicher Commit' in text:return 'memory_commit_low'
    if '4 GiB' in text:return 'memory_low'
    if 'laeuft' in text or 'running' in text or 'schliessen' in text:return 'game_running'
    if 'Speicher' in text and 'genug' in text:return 'disk_low'
    if 'Spielversion' in text:return 'source_invalid'
    if 'LAN' in text or 'Netzwerk' in text or 'Lobby' in text:return 'lan_failed'
    return 'operation_failed'


def diagnostic_failure(error):
    """Keep technical categories and source locations out of free-form logs."""
    tool_root=Path(__file__).resolve().parents[1]
    result={'kind':'unexpected','component':None,'line':None,'system_code':None}
    seen=set()
    for _ in range(4):
        if error is None or id(error) in seen:break
        seen.add(id(error))
        if isinstance(error,Cancelled):kind='cancelled'
        elif isinstance(error,(TimeoutError,subprocess.TimeoutExpired)):kind='timeout'
        elif isinstance(error,http.client.HTTPException):kind='http_error'
        elif isinstance(error,OSError):kind='os_error'
        elif isinstance(error,content.InventoryMismatch) or (
                isinstance(error,ValueError) and isinstance(getattr(error,'inventory',None),dict)):
            kind='inventory_mismatch'
            result['inventory']=error.inventory
        elif isinstance(error,(ValueError,KeyError,TypeError)):kind='invalid_input'
        elif isinstance(error,RuntimeError):kind='runtime_error'
        else:kind='unexpected'
        result['kind']=kind
        number=getattr(error,'winerror',None)
        if number is None:number=getattr(error,'errno',None)
        if type(number) is int and -(2**31)<=number<2**31:result['system_code']=number
        if isinstance(error,NativeStartupError):
            result.update(native_start_stage=error.native_start_stage,native_exit_code=error.native_exit_code)
            if error.network_probe_failure is not None:
                probe,step,number=error.network_probe_failure
                result.update(network_probe=probe,network_probe_step=step,winsock_code=number)
        reason=getattr(error,'reason',None)
        if reason in ('provider','sublayer','shape','address'):result['policy_reason']=reason
        if isinstance(error,LanHubError) and error.winsock_code is not None:
            result['winsock_code']=error.winsock_code
        frame=error.__traceback__
        while frame:
            path=Path(frame.tb_frame.f_code.co_filename).absolute()
            if path.suffix=='.py' and path.is_relative_to(tool_root):
                result.update(component=path.stem,line=frame.tb_lineno)
            frame=frame.tb_next
        error=error.__cause__ or error.__context__
    return result


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--app',required=True);parser.add_argument('--operation',required=True)
    args=parser.parse_args()
    output=sys.stdout;lock=threading.Lock()
    def emit(kind,**fields):
        # Strict JSON: the window stops reading its backend at a line it cannot parse. Values from other players are
        # checked where they arrive; an event that still cannot be written is dropped, a result is an error.
        try:line=json.dumps({'kind':kind,**fields},ensure_ascii=True,allow_nan=False)
        except (TypeError,ValueError,RecursionError):
            if kind=='result':raise ValueError('internal_error') from None
            line=json.dumps({'kind':'online_note','code':'event_invalid'})
        with lock:
            output.write(line+'\n');output.flush()
    desktop=None;request=None
    try:
        app=graphics._plain(args.app)
        if Path(__file__).resolve()!=app/'Package/Tools/installer/desktop_backend.py':raise ValueError('package_invalid')
        desktop=Desktop(app,emit,args.operation)
        request=json_record(sys.stdin.buffer.read(32769),32768)
        with redirect_stdout(Console(emit)):
            result=dispatch(desktop,request)
        emit('result',data=result);return 0
    except Exception as error:
        private=isinstance(request,dict) and request.get('action') in ('internet-create','internet-join','crossplay-create','crossplay-join','lobby-create','lobby-join','discord-connect')
        emit('error',code=error_code(error),detail='' if private else str(error)[:512],
             diagnostic=diagnostic_failure(error));return 2
    finally:
        if desktop is not None and desktop.cancel.exists():desktop.cancel.unlink()


if __name__=='__main__':raise SystemExit(main())
