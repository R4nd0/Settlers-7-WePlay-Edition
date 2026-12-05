"""Parent-owned x64 SDK helper attachment to an already isolated D3D9 game."""
from contextlib import ExitStack
import ctypes as C
from ctypes import wintypes as W
import json
import math
import os
import secrets
import shutil
import struct
import subprocess
import time

from . import recover, on12_reconstruction_worker as worker
from .capture_bootstrap import digest
from .on12_reconstruction_transport import process_identity

MODES = worker.MODES
CONNECTION = struct.Struct('<4I4Q4I8IfI')
COMMAND = struct.Struct('<4I')


def configuration(source, peer, handles, nonce, render_size, output_size, *, encoding, units_to_meters, mode='auto', sequence=1, depth_flags=0,device_generation=None):
    if (type(sequence) is not int or not 1 <= sequence <= 0xffffffff or mode not in MODES
            or type(encoding) is not int or encoding not in (1, 2, 3) or type(depth_flags) is not int or not 0 <= depth_flags <= 3
            or type(units_to_meters) not in (int, float) or not math.isfinite(units_to_meters) or not 0 < units_to_meters <= 1e9
            or not isinstance(nonce, str) or len(nonce) != 32 or any(c not in '0123456789abcdef' for c in nonce)
            or type(handles) is not tuple or len(handles) != 2 or any(type(h) is not int or not 0 < h < 0xfffffffc or h % 4 for h in handles) or handles[0] == handles[1]):
        raise ValueError('Invalid SDK connection configuration.')
    for value in (source, peer):
        if (not isinstance(value, dict) or type(value.get('pid')) is not int or not 0 < value['pid'] <= 0xffffffff
                or type(value.get('creation')) is not int or not 0 < value['creation'] <= 0xffffffffffffffff):
            raise ValueError('SDK connection requires recorded process identities.')
    if source['pid'] == peer['pid'] or source.get('parent') != peer.get('parent') or source.get('parent') != os.getpid():
        raise ValueError('The isolated source and SDK helper must be owned siblings.')
    if (type(render_size) is not tuple or type(output_size) is not tuple or len(render_size) != 2 or len(output_size) != 2
            or any(type(n) is not int for n in (*render_size, *output_size))):
        raise ValueError('SDK connection requires explicit integer extents.')
    sw, sh = render_size; ow, oh = output_size
    if not (640 <= sw <= ow <= 4096 and 360 <= sh <= oh <= 4096 and sw * oh == sh * ow and ow <= sw * 2 and oh <= sh * 2):
        raise ValueError('Unsupported SDK scene extent.')
    packet = CONNECTION.pack(CONNECTION.size, 1, source['pid'], peer['pid'], source['creation'], peer['creation'], *handles,
                             *(int(nonce[n:n+8], 16) for n in range(0, 32, 8)), sw, sh, ow, oh, depth_flags, encoding, MODES[mode], 0, units_to_meters, 0)
    if device_generation is None:return COMMAND.pack(COMMAND.size + len(packet),1,sequence,1)+packet
    if type(device_generation) is not int or not 1<=device_generation<=0xffffffffffffffff:raise ValueError('Use the recorded native device generation.')
    return COMMAND.pack(COMMAND.size+len(packet)+8,2,sequence,1)+packet+struct.pack('<Q',device_generation)


class Session:
    def __init__(self, build, case, render_size, output_size, *, encoding, units_to_meters, mode='auto', depth_flags=0, worker_cpus='shared'):
        if worker_cpus not in ('shared', 'separate'): raise ValueError('Unknown SDK worker CPU policy.')
        self.worker_cpus = worker_cpus
        self.build, self.manifest = worker.verify_build(build)
        if self.manifest['role'] != 'worker': raise ValueError('The game needs the actual x64 SDK worker.')
        self.case = recover.lab(case); self.render_size, self.output_size = render_size, output_size
        self.encoding, self.units, self.mode, self.depth_flags = encoding, units_to_meters, mode, depth_flags
        # Validate all caller-controlled semantics before deploying or starting anything.
        sample = dict(pid=1, creation=1, parent=os.getpid())
        configuration(sample, {**sample, 'pid': 2}, (4, 8), '1'*32, render_size, output_size, encoding=encoding, units_to_meters=units_to_meters, mode=mode, depth_flags=depth_flags)
        self.directory = self.case / 'reconstruction-worker'; self.leases = ExitStack(); self.pins = {}
        self.process = self.identity = self.source = None; self.remote = []; self.prepared = self.started = self.acknowledged = self.failed = False
        self.started_at = 0.0; self.report = dict(format='s7-on12-reconstruction-parent-v1', game_started_by_helper=False, errors=[])
        self.command_sequence=0;self.generation=0;self.wanted=True;self.attempted_generations=set();self.runs=[];self.current=None;self.discarded_before_bind=False

    def prepare(self):
        if self.prepared or self.directory.exists(): raise ValueError('Use a fresh SDK helper directory.')
        from .load_hook import file_lease
        worker.verify_build(self.build); self.directory.mkdir()
        for name in (worker.program('worker'), *worker.runtime(self.manifest)):
            shutil.copyfile(self.build / name, self.directory / name); self.pins[name] = self.manifest['files'][name]
            self.leases.enter_context(file_lease(self.directory / name))
            if digest(self.directory / name) != self.pins[name]: raise RuntimeError('SDK helper changed while staging.')
        self.prepared = True

    @staticmethod
    def kernel():
        k = C.WinDLL('kernel32', use_last_error=True)
        for name, args, result in (
            ('GetCurrentProcess', [], W.HANDLE), ('CloseHandle', [W.HANDLE], W.BOOL),
            ('DuplicateHandle', [W.HANDLE, W.HANDLE, W.HANDLE, C.POINTER(W.HANDLE), W.DWORD, W.BOOL, W.DWORD], W.BOOL),
            ('SetProcessAffinityMask', [W.HANDLE, C.c_size_t], W.BOOL),
            ('GetProcessAffinityMask', [W.HANDLE, C.POINTER(C.c_size_t), C.POINTER(C.c_size_t)], W.BOOL),
            ('GetPriorityClass', [W.HANDLE], W.DWORD), ('SetPriorityClass', [W.HANDLE, W.DWORD], W.BOOL)):
            fn = getattr(k, name); fn.argtypes, fn.restype = args, result
        return k

    def publish(self):
        try:
            recover._atomic(self.case / 'on12-reconstruction-parent.private.json', json.dumps(self.report, indent=2).encode())
            return True
        except OSError as error:
            # Diagnostic output must not discard the live isolated game.
            self.report['report_io_failed'] = type(error).__name__
            return False

    def start(self, owned,state):
        import msvcrt
        if not self.prepared or self.remote or self.process is not None and self.process.poll() is None:raise RuntimeError('The previous SDK connection is still live or unacknowledged.')
        generation=state['reconstruction_device_generation']
        if generation in self.attempted_generations:raise RuntimeError('This device generation already had an SDK attachment attempt.')
        render_size=(state.get('scene_width'),state.get('scene_height'));output_size=(state.get('output_width'),state.get('output_height'))
        sample=dict(pid=1,creation=1,parent=os.getpid());sequence=max(self.command_sequence,state.get('reconstruction_sequence',0))+1
        configuration(sample,{**sample,'pid':2},(4,8),'1'*32,render_size,output_size,encoding=self.encoding,units_to_meters=self.units,mode=self.mode,depth_flags=self.depth_flags,sequence=sequence,device_generation=generation)
        owned.owned(); self.source = owned
        source = process_identity(owned, owned.executable, owned.expected)
        k = self.kernel(); source_mask, system = C.c_size_t(), C.c_size_t()
        if not k.GetProcessAffinityMask(int(owned._handle), C.byref(source_mask), C.byref(system)) or not source_mask.value:
            raise C.WinError(C.get_last_error())
        priority = k.GetPriorityClass(int(owned._handle))
        if not priority: raise C.WinError(C.get_last_error())
        fds = []
        try:
            ar, aw = os.pipe(); fds.extend((ar, aw)); br, bw = os.pipe(); fds.extend((br, bw))
            self.command_sequence=sequence
            self.generation=generation;self.attempted_generations.add(generation);self.acknowledged=False;self.discarded_before_bind=False
            self.render_size=render_size;self.output_size=output_size
            run=self.directory/f'run-{self.command_sequence:06d}';run.mkdir();channels=ExitStack();errors=channels.enter_context((run/'worker-errors.private.txt').open('xb'))
            nonce = secrets.token_hex(16); executable = self.directory / worker.program('worker')
            self.current=dict(process=None,directory=run,channels=channels,retired=False,sequence=self.command_sequence,generation=generation)
            self.runs.append(self.current)
            self.process=None
            self.process = subprocess.Popen([str(executable), '--worker', nonce], cwd=run, stdin=ar, stdout=bw, stderr=errors, close_fds=True, creationflags=subprocess.CREATE_NO_WINDOW)
            self.current['process']=self.process
            self.started = True; self.started_at = time.monotonic()
            self.identity = process_identity(self.process, executable, self.pins[executable.name])
            self.current['identity']=self.identity
            # shared: the game's own CPU budget, so SDK and TAA runs stay comparable.
            # separate: the remaining CPUs, so the worker's display pacing never
            # takes a core from the game (falls back to shared if none remain).
            worker_mask = system.value & ~source_mask.value if self.worker_cpus == 'separate' else 0
            worker_mask = worker_mask or source_mask.value
            if not k.SetProcessAffinityMask(int(self.process._handle), worker_mask) or not k.SetPriorityClass(int(self.process._handle), priority):
                raise C.WinError(C.get_last_error())
            actual_mask = C.c_size_t()
            if not k.GetProcessAffinityMask(int(self.process._handle), C.byref(actual_mask), C.byref(system)) or actual_mask.value != worker_mask or k.GetPriorityClass(int(self.process._handle)) != priority:
                raise RuntimeError('SDK helper CPU budget differs from the requested policy.')
            for fd in (br, aw):
                handle = W.HANDLE()
                if not k.DuplicateHandle(k.GetCurrentProcess(), msvcrt.get_osfhandle(fd), int(owned._handle), C.byref(handle), 0, False, 2):
                    raise C.WinError(C.get_last_error())
                self.remote.append(int(handle.value))
            packet = configuration(source, self.identity, tuple(self.remote), nonce, self.render_size, self.output_size,
                                   encoding=self.encoding, units_to_meters=self.units, mode=self.mode, depth_flags=self.depth_flags,sequence=self.command_sequence,device_generation=generation)
            for key in ('worker_exit_code','worker_result','ready','applied','fallback','config_hr','acknowledged'):self.report.pop(key,None)
            self.report.update(source=source,worker=self.identity,cpu_affinity_mask=source_mask.value,worker_affinity_mask=worker_mask,worker_cpus=self.worker_cpus,priority_class=priority,command_published=False,command_sequence=self.command_sequence,device_generation=generation,render_size=list(self.render_size),output_size=list(self.output_size),color_encoding=self.encoding)
            recover._atomic(self.case / 'on12-reconstruction.private.command', packet)
            self.report['command_published'] = True; self.publish()
        finally:
            for fd in fds: os.close(fd)

    def close_unconsumed(self):
        if not self.remote: return
        # Only a terminal owner-thread ACK may establish non-consumption. Never
        # close an uncertain handle value: the source may already have reused it.
        self.source.owned(); k = self.kernel()
        for raw in self.remote:
            local = W.HANDLE()
            if not k.DuplicateHandle(int(self.source._handle), raw, k.GetCurrentProcess(), C.byref(local), 0, False, 3):
                raise C.WinError(C.get_last_error())
            k.CloseHandle(local)
        self.remote.clear()

    def observe(self, owned):
        if self.failed: return
        try:
            try: state = json.loads(recover._read(self.case / 'on12-spatial-live.private.json', 131072)[0])
            except FileNotFoundError: return
            except PermissionError:
                # Windows denies the read while the renderer replaces the file
                # or another diagnostic reader holds it; retry on the next poll.
                self.report['live_snapshot_retries'] = self.report.get('live_snapshot_retries', 0) + 1
                return
            except RuntimeError as error:
                # The renderer atomically replaces this telemetry file. A
                # concurrent replacement grants no ACK and changes no handles;
                # observe the next stable snapshot on the next owner poll.
                if str(error) != 'Recovery input changed during its read.': raise
                self.report['live_snapshot_retries'] = self.report.get('live_snapshot_retries', 0) + 1
                return
            generation=state.get('reconstruction_device_generation')
            device_ready=(state.get('initialized') is True and state.get('scene_only') is True and state.get('stopped') is False and state.get('failure')==0
                          and state.get('reconstruction_reconnect_supported') is True and state.get('reconstruction_device_ready') is True
                          and type(generation) is int and 1<=generation<=0xffffffffffffffff)
            if not self.started:
                if device_ready:self.start(owned,state)
                return
            observed_sequence = state.get('reconstruction_sequence')
            if type(observed_sequence) is int and observed_sequence>=self.command_sequence and state.get('reconstruction_config_complete') is True:
                if not self.acknowledged:
                    if observed_sequence!=self.command_sequence:raise RuntimeError('SDK command was replaced before ownership was acknowledged; uncertain handles retained until source exit.')
                    if state.get('reconstruction_pipes_consumed') is True: self.remote.clear()
                    elif state.get('reconstruction_pipes_consumed') is False: self.close_unconsumed()
                    else: raise RuntimeError('SDK connection has no ownership acknowledgement.')
                    self.acknowledged = True
                    self.discarded_before_bind=state.get('reconstruction_hr')!=0 and type(generation) is int and generation>self.generation and state.get('reconstruction_pipes_consumed') is False
                self.report.update(acknowledged=True, observed_sequence=observed_sequence, config_hr=state.get('reconstruction_hr'), ready=state.get('reconstruction_ready'),
                                   provider=state.get('reconstruction_provider'), applied=state.get('reconstruction_applied'), fallback=state.get('reconstruction_fallbacks'))
                if state.get('reconstruction_accepted_sequence',0)>=self.command_sequence:self.wanted=state.get('reconstruction_desired') is True
                self.publish()
                if state.get('reconstruction_hr')!=0 and not self.discarded_before_bind:raise RuntimeError('The render thread rejected SDK attachment.')
            elif not self.acknowledged and time.monotonic() - self.started_at > 30:
                raise RuntimeError('SDK connection acknowledgement timed out; uncertain handles retained until source exit.')
            if self.acknowledged and self.process is not None and self.process.poll() is not None:self.retire_current()
            if (device_ready and self.wanted and self.acknowledged and generation>self.generation and state.get('reconstruction_ready') is False
                    and self.process is not None and self.process.poll() is not None):
                if self.process.poll()!=0 and not self.discarded_before_bind:raise RuntimeError('The retired SDK worker did not exit normally.')
                self.start(owned,state)
        except (OSError, RuntimeError, ValueError) as error:
            self.failed = True; self.report['errors'].append(dict(type=type(error).__name__, message=str(error)[:512])); self.publish()

    def retire_current(self):
        if self.current is None or self.current['retired'] or self.process is None or self.process.poll() is None:return
        record=dict(sequence=self.current['sequence'],device_generation=self.current['generation'],worker=self.current.get('identity'),exit_code=self.process.poll(),discarded_before_bind=self.discarded_before_bind)
        path=self.current['directory']/'worker-result.private.json'
        if path.exists():record['worker_result']=json.loads(recover._read(path,16384)[0])
        self.current['channels'].close();self.current['retired']=True
        self.report.setdefault('runs',[]).append(record);self.report['worker_exit_code']=record['exit_code']
        if 'worker_result' in record:self.report['worker_result']=record['worker_result']
        self.publish()

    def close(self):
        try:
            if self.process is not None:
                # Source exit closes its private endpoints. No game is stopped here.
                try: self.process.wait(timeout=12)
                except subprocess.TimeoutExpired:
                    process_identity(self.process, self.directory / worker.program('worker'), self.pins[worker.program('worker')])
                    self.process.terminate(); self.process.wait(timeout=10); self.report['helper_forced'] = True
                self.report['worker_exit_code'] = self.process.poll()
                self.retire_current()
            self.report['uncertain_handles_retained_until_source_exit'] = len(self.remote)
            if self.prepared: self.publish()
        finally:
            for run in self.runs:run['channels'].close()
            self.leases.close()
