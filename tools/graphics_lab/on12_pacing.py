"""Read-only, PID-scoped pacing for an attached SDK case and its TAA fallback.

No game launch, input, memory writes, scheduling changes or game stop. Camera,
capture, render-epoch and CPU-affinity/priority changes invalidate an interval.
"""
import argparse
import ctypes as C
from ctypes import wintypes as W
import json
import math
import subprocess
import time
import uuid

from . import game, recover, on12_spatial
import observe_game as telemetry


def interval_identity(value,mode):
    if mode not in ('sdk','taa'):raise ValueError('Unknown reconstruction measurement mode.')
    if (not isinstance(value,dict) or value.get('format')!='s7-on12-spatial-live-v1' or value.get('initialized')is not True or value.get('scene_only')is not True
            or value.get('stopped')is not False or value.get('failure')!=0 or value.get('automatic_continuous')is not True
            or value.get('pacing_camera_valid')is not True or value.get('scene_capture_remaining')!=0
            or value.get('reconstruction_config_complete')is not True or value.get('reconstruction_device_ready')is not True):raise ValueError('Wait for an active scene, camera and completed commands.')
    fields=('presents','pacing_camera_frame','pacing_camera_changes','pacing_camera_invalid_frames','automatic_pixel_readbacks',
            'automatic_sequence','automatic_epoch','reconstruction_sequence','reconstruction_device_generation',
            'scene_capture_sequence','scene_captured_frames','scene_width','scene_height','output_width','output_height','native_aa_last_frame')
    if any(type(value.get(k))is not int or value[k]<0 for k in fields):raise ValueError('Incomplete native interval observation.')
    frame=value['presents']
    if frame<=0 or not frame-1<=value['pacing_camera_frame']<=frame+1 or value['native_aa_last_frame']<frame-1:
        raise ValueError('A current camera and the common original-AA profile are required.')
    if value.get('reconstruction_fallback_antialiasing')!=0:raise ValueError('Use the same original-AA profile for both cost intervals.')
    kernel=value.get('native_aa_kernel')
    if value.get('native_aa_sample_hr')!=0 or type(kernel)not in(int,float) or not math.isfinite(kernel) or not 0<kernel<=1:raise ValueError('The common original-AA kernel is not verified.')
    if mode=='sdk':
        if (value.get('reconstruction_ready')is not True or value.get('reconstruction_failed')!=0
                or value.get('reconstruction_submitted',0)<64 or value.get('reconstruction_ready_frame',0)<frame-1):raise ValueError('SDK rendering is not warmed and current.')
    elif (value.get('reconstruction_ready')is not False or value.get('reconstruction_desired')is not False
            or value.get('taa_hr')!=0 or value.get('taa_applied_frames',0)<64 or value.get('taa_ready_frame',0)<frame-1):
        raise ValueError('Native TAA is not warmed and current after explicit SDK disable.')
    return tuple(value[k] for k in fields if k not in ('presents','pacing_camera_frame','native_aa_last_frame'))+(value.get('native_aa_kernel'),value.get('reconstruction_provider'))


def cpu_budget(api,handle):
    mask,system=C.c_size_t(),C.c_size_t()
    if not api.k.GetProcessAffinityMask(handle,C.byref(mask),C.byref(system)) or not mask.value:raise RuntimeError('CPU affinity readback failed.')
    priority=api.k.GetPriorityClass(handle)
    if not priority:raise RuntimeError('CPU priority readback failed.')
    return dict(affinity_mask=mask.value,logical_processors=mask.value.bit_count(),priority_class=priority)


class Reader:
    def __init__(self,api,path,identity):
        self.api=api;self.pid=identity['pid'];self.path=recover.plain(path);self.created=identity['creation'];self.parent=identity['parent'];self.handle=None
        if game.digest(self.path)!=identity['sha256']:raise ValueError('Recorded executable changed.')
        rows=[p for p in api.snapshot(2,0,telemetry.Process,'Process32FirstW','Process32NextW') if p.pid==self.pid]
        if len(rows)!=1 or rows[0].parent!=self.parent:raise ValueError('The recorded owned process or parent changed.')
        self.handle=api.k.OpenProcess(0x100400,False,self.pid) # SYNCHRONIZE | QUERY_INFORMATION, no VM rights.
        if not self.handle:raise RuntimeError('Read-only process query failed.')
        try:self.observe()
        except BaseException:self.close();raise
    def observe(self):
        code=W.DWORD()
        if (not self.api.k.GetExitCodeProcess(self.handle,C.byref(code)) or code.value!=259 or self.api.path(self.handle)!=self.path
                or self.api.times(self.handle)[0]!=self.created):raise RuntimeError('The recorded process exited or changed.')
        return dict(cpu_seconds=self.api.times(self.handle)[1],budget=cpu_budget(self.api,self.handle))
    def close(self):
        if self.handle:self.api.k.CloseHandle(self.handle);self.handle=None


def measure(case,host_build,output,presentmon,mode,*,seconds=15):
    if type(seconds)is not int or not 10<=seconds<=45 or mode not in ('sdk','taa'):raise ValueError('Use a short 10–45 second interval and explicit renderer mode.')
    case=recover.lab(case);output=recover.lab(output)
    if output.exists() or not output.parent.is_dir() or (case/'result.private.json').exists():raise ValueError('Use a live isolated case and fresh result directory.')
    build,manifest=on12_spatial.verify_build(host_build)
    read=lambda name:json.loads(recover._read(case/name,32768)[0])
    owned=read('owned.private.json');parent=read('on12-reconstruction-parent.private.json');init=read('on12-spatial-initialized.private.json')
    source=parent['source'];executable=recover.plain(owned['path'])
    options=game.ROOT/'work/sg24/LocalData/ProfileRoot/THE SETTLERS 7 - History Edition/Options.ini';options_pin=game.digest(options)
    if (executable!=(game.ROOT/'work/sg24/Base/Bin/Settlers7R.exe').resolve() or source['pid']!=owned['pid'] or source['parent']!=owned['parent']
            or source['sha256']!=owned['sha256'] or owned['sha256']!=on12_spatial.loader.UBI or parent.get('errors')
            or init.get('succeeded')is not True or init.get('dll_sha256')!=manifest['files'][on12_spatial.DLL]):raise ValueError('The owned source or initialized host differs.')
    collector=telemetry.validate_presentmon(presentmon);api=telemetry.Windows();handles=[];capture=None
    try:
        source_reader=Reader(api,executable,source);handles.append(source_reader)
        modules=[m for m in api.snapshot(0x18,source['pid'],telemetry.Module,'Module32FirstW','Module32NextW') if m.name.casefold()==on12_spatial.DLL.casefold()]
        if len(modules)!=1 or recover.plain(modules[0].path)!=build/on12_spatial.DLL:raise ValueError('The loaded spatial host differs from its frozen build.')
        if mode=='sdk':
            worker=parent['worker'];frozen=read('on12-reconstruction-worker-build.private.json')
            if worker['parent']!=source['parent'] or worker['sha256']!=frozen['files']['on12_reconstruction_worker.exe']:raise ValueError('The SDK helper identity differs.')
            handles.append(Reader(api,case/'reconstruction-worker/on12_reconstruction_worker.exe',worker))
        elif parent.get('worker_exit_code')!=0:raise ValueError('Wait for the disabled SDK helper to exit normally.')
        def observe():
            state=read('on12-spatial-live.private.json');identity=interval_identity(state,mode)
            if game.digest(options)!=options_pin:raise RuntimeError('The actual private graphics options changed.')
            foreground=W.DWORD();api.u.GetWindowThreadProcessId(api.u.GetForegroundWindow(),C.byref(foreground))
            if foreground.value!=source['pid']:raise RuntimeError('The admitted game lost the foreground.')
            processes=[p.observe() for p in handles];budget=processes[0]['budget']
            if any(p['budget']!=budget for p in processes):raise RuntimeError('Source and SDK helper CPU budgets differ.')
            return dict(state=state,identity=identity,processes=processes,budget=budget,monotonic_ns=time.monotonic_ns())
        before=observe();output.mkdir();rows=[before];violations=[]
        with (output/'presentmon.log').open('xb') as log:
            capture=subprocess.Popen(telemetry.presentmon_command(collector,source['pid'],seconds,output/'frames.csv','S7On12-'+uuid.uuid4().hex),
                                     stdout=log,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
            deadline=time.monotonic()+seconds+15
            while capture.poll()is None:
                if time.monotonic()>deadline:raise RuntimeError('The owned collector exceeded its lifetime.')
                try:
                    row=observe();rows.append(row)
                    if row['identity']!=before['identity'] or row['budget']!=before['budget']:violations.append('camera/capture/epoch/budget changed')
                except (OSError,ValueError,RuntimeError) as error:violations.append(str(error)[:200])
                time.sleep(.5)
        try:after=observe();rows.append(after)
        except (OSError,ValueError,RuntimeError) as error:violations.append(str(error)[:200]);after=rows[-1]
        if after['identity']!=before['identity'] or after['budget']!=before['budget']:violations.append('final interval identity changed')
        frames=telemetry.summarize_frames(output/'frames.csv',source['pid']);diagnostics=telemetry.collector_diagnostics(output/'presentmon.log')
        complete=(capture.returncode==0 and not violations and diagnostics['recording_started'] and diagnostics['recording_stopped']
                  and not any(diagnostics[k] for k in ('event_overflow_warning','etw_events_lost','log_truncated')) and frames['status']=='frames-observed'
                  and len(frames.get('swapchains',[]))==1 and after['state']['presents']>before['state']['presents'])
        cpu=sum(p['cpu_seconds'] for p in after['processes'])-sum(p['cpu_seconds'] for p in before['processes'])
        result=dict(format='s7-on12-pacing-v1',mode=mode,measurement_complete=complete,seconds=seconds,frames=frames,diagnostics=diagnostics,
                    budget=before['budget'],source_and_helper_cpu_seconds=cpu,observer_seconds=(after['monotonic_ns']-before['monotonic_ns'])/1e9,
                    source=source,host_sha256=manifest['files'][on12_spatial.DLL],options_sha256=options_pin,
                    collector_sha256=telemetry.PRESENTMON_SHA,collector_exit_code=capture.returncode,violations=sorted(set(violations)),observations=rows,
                    game_modified=False,game_terminated=False,limitations=['Short CPU-present-interval measurement, not displayed-frame latency or universal performance.','Simulation may advance during each interval.'])
        (output/'receipt.private.json').write_text(json.dumps(result,indent=2)+'\n');return result
    finally:
        if capture is not None and capture.poll()is None:capture.terminate();capture.wait(timeout=5)
        for handle in reversed(handles):handle.close()


def compare(sdk,taa):
    if any(r.get('format')!='s7-on12-pacing-v1' or r.get('measurement_complete')is not True for r in (sdk,taa)) or sdk.get('mode')!='sdk' or taa.get('mode')!='taa':
        raise ValueError('Two complete SDK/TAA intervals are required.')
    if any(sdk.get(k)!=taa.get(k) for k in ('source','host_sha256','options_sha256','budget','seconds')):raise ValueError('Source, settings or CPU budget differ between intervals.')
    common=('pacing_camera_changes','pacing_camera_invalid_frames','automatic_epoch','automatic_sequence','scene_width','scene_height','output_width','output_height','native_aa_kernel')
    states=[r['observations'][n]['state'] for r in (sdk,taa) for n in (0,-1)]
    if any(any(s.get(k)!=states[0].get(k) for k in common) for s in states[1:]):raise ValueError('The common scene changed between intervals.')
    a,b=(r['frames']['swapchains'][0] for r in (sdk,taa))
    return dict(format='s7-on12-pacing-comparison-v1',budget=sdk['budget'],sdk=a,taa=b,
                sdk_cpu_frame_rate_change_percent=100*(a['cpu_frame_rate_hz']/b['cpu_frame_rate_hz']-1),
                sdk_mean_frame_ms_delta=a['mean_frame_ms']-b['mean_frame_ms'],
                limitations=['One short interval per mode; simulation can advance.','CPU-present intervals are not displayed-frame latency.'])


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('case','host-build','output','presentmon'):parser.add_argument('--'+name,required=True)
    parser.add_argument('--mode',choices=('sdk','taa'),required=True);parser.add_argument('--seconds',type=int,default=15);args=parser.parse_args()
    result=measure(args.case,args.host_build,args.output,args.presentmon,args.mode,seconds=args.seconds)
    print(json.dumps({k:result[k] for k in ('mode','measurement_complete','frames','budget','source_and_helper_cpu_seconds','violations')}))

if __name__=='__main__':main()
