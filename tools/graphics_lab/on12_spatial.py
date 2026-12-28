"""Opt-in native D3D12 spatial pass; authored GPU tests and isolated game host."""
from contextlib import ExitStack
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess

from . import capture_bootstrap as loader, recover

ROOT = Path(__file__).resolve().parents[2]
DLL = 'WePlayOn12SpatialLab.dll'
SOURCES = ('on12_frame_context.h', 'on12_frame_context.cpp', 'on12_spatial_pass.h',
           'on12_spatial_pass.cpp', 'on12_spatial_pass.hlsl', 'on12_spatial_hook.cpp',
           'on12_spatial_hook.def', 'on12_spatial_gpu.cpp', 'water_on12_identity.h',
           'on12_output_window.h', 'on12_output_window.cpp', 'on12_output_window_fixture.cpp',
           'on12_scene_targets.h', 'on12_scene_targets.cpp', 'on12_scene_boundary.h', 'on12_fog_finite.h', 'on12_scene_abi_fixture.cpp',
           'on12_temporal_inputs.h', 'on12_temporal_inputs_fixture.cpp','on12_depth_capture.h',
           'on12_native_scope.h','on12_native_scope_fixture.cpp','on12_native_temporal.h','on12_native_temporal.cpp',
           'on12_scene_projection.h','on12_temporal.h','on12_temporal.cpp',
           'on12_projection_binding.h','on12_projection_jitter.h','on12_projection_jitter_fixture.cpp','on12_native_temporal_gpu.cpp','on12_jitter_program.h')
BINARIES = (DLL, 'on12_spatial_gpu.exe', 'on12_output_window_fixture.exe', 'on12_scene_abi_fixture.exe', 'on12_temporal_inputs_fixture.exe','on12_native_scope_fixture.exe')
BINARIES += ('on12_projection_jitter_fixture.exe','on12_projection_jitter_gpu.exe')
BINARIES += ('on12_motion_pose_fixture.exe',)
BINARIES += ('on12_reactive_probe_fixture.exe',)
SOURCES += ('on12_reactive_probe.h','on12_reactive_probe_fixture.cpp')
SOURCES += ('on12_alpha_history_policy.h',)
SOURCES += ('on12_alpha_dependencies.h','on12_colour_motion_policy.h','on12_native_colour_packet.h','on12_pose_bindings.h')
SOURCES += ('on12_scene_extent.h',)
SOURCES += ('on12_frame_generation_wire.h', 'on12_presentation_control.h', 'on12_worker_presentation.h', 'on12_own_present.h', 'on12_loading_control.h', 'on12_worker_presentation_fixture.cpp')
BINARIES += ('on12_worker_presentation_fixture.exe',)
SOURCES += ('on12_scene_capture.h',)
SOURCES += ('on12_frame_pacing_policy.h', 'on12_remaster_relief.h', 'on12_frame_limiter.h', 'on12_frame_pacing_fixture.cpp', 'windows_system_file.h')
SOURCES += ('on12_sun_mask_pass.h', 'on12_scene_light.h', 'on12_scene_light_fixture.cpp', 'on12_frame_generation_camera.h', 'remaster_frame_contract.h', 'on12_remaster_passes.h')
SOURCES += ('on12_rest_hold.h', 'on12_rest_hold.cpp', 'on12_rest_hold.hlsl', 'on12_rest_hold_fixture.cpp')
SOURCES += ('remaster_fx.h',)
SOURCES += ('remaster_material.h', 'remaster_water.h', 'remaster_ui.h', 'remaster_foliage.h')
SOURCES += ('remaster_roads.h',)
SOURCES += ('remaster_farground.h', 'remaster_slots.h')
SOURCES += ('remaster_units.h',)
SOURCES += ('remaster_cloth.h',)
SOURCES += ('on12_reconstruction_session.h','on12_reconstruction_session.cpp','on12_reconstruction_resolve.h','on12_reconstruction_resolve.cpp','on12_reconstruction_resolve.hlsl',
            'on12_reconstruction_depth.h','on12_reconstruction_depth_pass.h','on12_reconstruction_link.h','on12_reconstruction_worker_protocol.h','on12_reconstruction_protocol.h')
SOURCES += ('on12_reactive_sources.h',)
SOURCES += ('on12_motion_pose.h','on12_motion_pose_fixture.cpp')
SOURCES += ('on12_resource_lifetime.h','on12_doodad_lifetime.h','on12_wrapper_teardown.h')
SOURCES += ('on12_motion_binding.h','on12_motion_binding.cpp','on12_motion_assets.h')
SOURCES += ('on12_native_mailbox.h','on12_native_mailbox_link.h')
SOURCES += ('on12_native_motion_client.h','on12_native_motion_packet.h','on12_pose_history.h')
SOURCES += ('on12_frame_temporal_gpu.h','on12_temporal_camera.h','on12_temporal_camera.cpp','on12_temporal_camera.hlsl',
            'on12_temporal_camera_pass.h','on12_temporal_camera_pass.cpp','on12_temporal_pass.h','on12_temporal_pass.cpp',
            'on12_temporal.hlsl','on12_temporal_graph.h','on12_temporal_graph.cpp','on12_temporal_pipeline.h','on12_temporal_pipeline.cpp')
# Modules and features of the hook: every file of that name, as in the build script.
SOURCES += tuple(sorted(path.name for path in (ROOT / 'native').glob('on12_spatial_hook_*.h')))
SOURCES += ('on12_hook_feature.h', 'on12_hook_feature_fixture.cpp', 'on12_feature_hold_gpu.h', 'on12_hook_cost_gpu.h')
MANIFEST = 'on12-spatial-build.json'
WINDOWS_ON12 = '8d79e366f97ea0236e57b3d597626c7072b67adc182a9780548e9e3926aaff9a'
SOURCE_ON12 = '24aceac4aa280d09f1ec2c4c9a2b3d784bf158fe1f0f23292ab1072db9187364'
TEMPORAL_ON12 = 'd2e9c5e28d0ddd42dbdf650ec76b9935ddb69b756c4e6a301272169fac0d465e'
MAILBOX_ON12 = '5d4aded05a3196629f2a89c4e90eede673fbfd4acadc0870cef04d5a3664fa59'
MAILBOX_CACHED_ON12 = '0f636db927e3ba40d09f5d72258245b8e170fd6f2adac58adbb0cc00000b3669'
MAILBOX_WRITE_ONLY_ON12 = '9ce32ac13b57a390c1010ab1ca922ecb17fdb6d21089e6d6962569356c9168a1'
MAILBOX_NONINDEXED_ON12 = 'd46a69c2a3849a932154209f7b052a1172e29c81716ad3702f0d0c87eabb7abc'
MAILBOX_REJECTION_ON12 = 'e1a7b49c3374f19413975d8cbe235b6b8a9587fc61519387df147e092c3eb506'
MAILBOX_INSTANCE_ON12 = '0a9c86933860618b8c0a9f349ff007b1dd47476148a5e1ec59b23f43917a16e0'
MAILBOX_INSTANCE_CONTENT_ON12 = '812585ba584bde4bdb1b5a527e4bfd2f83852daac6ed52534e2f436a417a1cc8'
MAILBOX_AUTOGEN_ON12 = 'ead5e7b1296061f27294db9a01ae752ea45baafc4e0b339c772a7706dfc71774'
MAILBOX_ATLAS_ON12 = '8417ad5b57473e3510aebc3fe74e5381d8debbf9c2b4713a0080f0e4c69fe272'
MAILBOX_ALPHA_SNAPSHOT_ON12 = '4eea29aafb14b173c9190565754264cf92f98943dada37a560bb45588e08f4c0'
MAILBOX_ZERO_ALPHA_ON12 = '2b60bfad8ab70db15108859cd0f4e52efae234cb29273e1a977e93d29723d3c2'
MAILBOX_UPLOAD_ON12 = '3554f58722ef9b77dcf93eca4c2c0b793aedd2f9435a157924bf1265f01d3bbb'
MAILBOX_FIFO_ON12 = '4d705276c4a2395f76ac89087c36d1c9b7f39a7d7a65185cd52b80885912d8be'
MAILBOX_SIMD_ON12 = '02cbf232bb4e063f9913df62258daeaa284ee3ea1d072fd1f852d5da1cf6c58d'
MAILBOX_RECEIPT_ON12 = 'f13c43e3de444c68b094d8c6cf632d463a110e266b64f31ce15956d1bff40996'
MAILBOX_DEFERRED_ON12 = 'b10628513bc721aa300cc5e6d482c4bd5491ca164a959312ca2e36a0ef5810ce'
MAILBOX_MATERIAL_ON12 = '12bfa205dd20c96e75708b0e2ac35ae33fd101609ec6e7f81d0c69ff72741d5f'
MAILBOX_QUEUE4096_ON12 = 'd504b50a1e5d76225c6326af5fcdb1d8bd5ce2b840a8c605918e167797a405ce'
MAILBOX_PLACEMENT_FAST_ON12 = '5d690ac92a8719cf46c89ffd0ac4b581f4db2ce27e8e6dd864c319ce1951ed64'
MAILBOX_COMPILED_POSE_ON12 = '8f710c4eb7e406c6ba58812860a59041f8ddc6d7d20975a9e7316a2bdf1a5562'
MAILBOX_DIRECT_POSE_ON12 = '68ac452ec02ff6df18a0e66ea5760652ed447c0b4a7847e910410a41532f67a3'
MAILBOX_COLOUR_ON12 = '3f70bf4040040b2f5d23c8da1a22f3db06b0f2a7d85f462617a76c1d2bb1781e'
# Graded reactive coverage (alpha/additive particles, reduced water value), 2026-12-01.
MAILBOX_GRADED_ON12 = 'bc698179d6fa76a9ee38bd419914d5610749dc908e0b11539dbb3b6b43e2ff35'
# Camera motion: static depth draws may stay untracked (motion by camera reprojection), 2026-12-01.
MAILBOX_CAMERA_ON12 = 'f6aa0b85884c64d51a9c85ba9a4c559876c52151942673aceb14e21d48d32ec5'
# Particle coverage scale for the graded reactive mask, 2026-12-01.
MAILBOX_PARTICLE_SCALE_ON12 = '736ffa354e2645a20866730a1fe4d3335324dde0b2425540eff05b8e6139ca01'
# Graded particles: non-finite colour with zero alpha is not reactive, 2026-12-01.
MAILBOX_PARTICLE_NAN_ON12 = '0ba3e2b414992084f3709f5ad5db766e479ed3e6699fb854d901611d23188469'
# Graded particles saturate before scaling (HDR additive glow), 2026-12-01.
MAILBOX_PARTICLE_CAP_ON12 = '612fb94f95ea4bb0c85b9bb03f1adb47bd7ed5101b6623c8e97f2f27b4e8695f'
# Graded particles: non-finite colour counts as the particle cap, 2026-12-02.
MAILBOX_PARTICLE_NONFINITE_ON12 = '1d5eca0ca723df1c6aa27771bc5ebcb84c282f1a9b21beaa518dadadd0ba9ece'
# Zero-product rule for vertex programs with POW (black water under On12), 2026-12-02.
MAILBOX_WATER_ZERO_ON12 = 'd97847dfa757485ee3f3d61da6b48cbf513152517a6683af82d8df6bb8ba2307'
# Prune completed D3D9On12 pin waits on every resource return, 2026-12-02.
MAILBOX_PIN_PRUNE_ON12 = '278bcdc39decc8a47cfbcc527acd334b616286bc87dce0ac7dc404cdc34a91e3'
# D3D9On12 VS key without the instance count + bounded PSO cache fallback, 2026-12-03.
MAILBOX_PSO_TRIM_ON12 = 'e2fdbc0bd82c2ee0e53ac58165937d942f98e0085040807e4d271a35b79c9c22'
# External presentation (worker owns the window's swap chain, frame generation).
MAILBOX_PRESENTATION_ON12 = 'c30cc81b432c9ad5efa03147b8913ff7f88ceb7d77c9817f1c35dcaae70be1e3'
# WePlay product runtime (on12_runtime_build --variant product, docs/ON12-PRODUCT-INTEGRATION.md).
# Until 2026-12-25; payloads built before that carry it.
PRODUCT_LOCKED_ON12 = '82229291e02e1897738031d7dc07d65e6d26d0f78742436ea327d7334094da8e'
# Draws without work pass no lock (docs/ON12-HOOK-CPU.md).
PRODUCT_NO_LOADING_ON12 = '9d26fadf96c1138399207077fc3a1bb193a236171cd51cec74117bb21820f6a4'
# Ready memory and known pipelines for view changes (docs/ON12-LOADING.md).
PRODUCT_READY_ON12 = '01dad212e5ed4d47d7c9a63cf4ed6a724b7cef2ce1cc1b8f0edbd1f41b3f9344'
# Cheaper draws: settled transitions, equal constants, whole-program optimisation (docs/ON12-DRAW-CPU.md).
PRODUCT_ON12 = '7a44bfba0d1c2173736847acb6bb1e0d79cd25b2446a86c71ed07e612df45103'


def verify_build(directory):
    directory = recover.lab(directory)
    raw, _ = recover._read(directory / MANIFEST, 16384)
    value = json.loads(raw.decode('utf-8-sig'))
    if (not isinstance(value, dict) or set(value) != {'format', 'settings_bytes', 'build_sha256', 'files'}
            or value['format'] != 's7-on12-spatial-build-v1' or value['settings_bytes'] != 16
            or not isinstance(value['files'], dict) or set(value['files']) != {*SOURCES, *BINARIES}
            or value['build_sha256'] != loader.digest(ROOT / 'native/on12_spatial_build.ps1')):
        raise ValueError('Unknown or stale native On12 spatial build.')
    for name, pin in value['files'].items():
        if loader.digest(directory / name) != pin or (name in SOURCES and loader.digest(ROOT / 'native' / name) != pin):
            raise ValueError('Native On12 spatial source or binary changed; rebuild.')
    return directory, value


def configuration(report, *, render_size=None, output_size=None, scene_only=False):
    report = recover.lab(report)
    text = str(report)
    raw = text.encode('utf-16le')
    if report.name != 'on12-spatial-live.private.json' or '\0' in text or len(raw) > 1022 or report.exists():
        raise ValueError('Use a fresh native On12 spatial report below work/.')
    if type(scene_only) is not bool:
        raise ValueError('Scene separation requires explicit boolean intent.')
    if render_size is None and output_size is None and not scene_only:
        return struct.pack('<3I', 1036, 1, 1) + raw.ljust(1024, b'\0')
    if (type(render_size) is not tuple or type(output_size) is not tuple or len(render_size) != 2 or len(output_size) != 2
            or any(type(x) is not int for x in (*render_size, *output_size))):
        raise ValueError('Upscaling requires explicit integer render and output extents.')
    sw, sh = render_size
    ow, oh = output_size
    if not (640 <= sw <= ow <= 4096 and 360 <= sh <= oh <= 4096 and ow <= sw * 2 and oh <= sh * 2 and sw * oh == sh * ow
            and (scene_only or sw < ow and sh < oh)):
        raise ValueError('Use native scene AA or an aspect-matched upscale of at most twice the internal resolution.')
    version = 3 if scene_only else 2
    return struct.pack('<7I', 1052, version, version, sw, sh, ow, oh) + raw.ljust(1024, b'\0')


def command(case, sequence, enabled):
    if type(sequence) is not int or not 1 <= sequence <= 0xffffffff or type(enabled) is not bool:
        raise ValueError('Spatial commands require a positive sequence and explicit boolean.')
    case = recover.lab(case)
    recover._atomic(case / 'on12-spatial.private.command', struct.pack('<4I', 16, 1, sequence, int(enabled)))


class Session:
    """Attach only after the source-bound water observer detached every hook."""
    def __init__(self, build, executable, case, *, render_size=None, output_size=None, scene_only=False):
        self.directory, self.build = verify_build(build)
        self.executable, self.case = recover.lab(executable), recover.lab(case)
        if loader.digest(self.executable) != loader.UBI:
            raise ValueError('The native spatial host requires the exact isolated Ubisoft original.')
        if any(a.is_relative_to(b) or b.is_relative_to(a) for a, b in
               ((self.directory, self.case), (self.directory, self.executable.parent))):
            raise ValueError('Keep spatial builds, game and diagnostic output separate.')
        self.config = configuration(self.case / 'on12-spatial-live.private.json', render_size=render_size, output_size=output_size, scene_only=scene_only)
        self.protocol = 'on12_scene' if scene_only else 'on12_upscale' if output_size is not None else 'on12_spatial'
        self.leases = ExitStack()
        self.prepared = self.initialized = False

    def prepare(self):
        from .load_hook import file_lease
        from . import dxwrapper
        try:
            for path, pin in ((self.directory / DLL, self.build['files'][DLL]),
                              (self.executable.with_name('d3d9.dll'), dxwrapper.STUB_SHA256),
                              (self.executable.with_name('dxwrapper.dll'), dxwrapper.DLL_SHA256)):
                self.leases.enter_context(file_lease(path))
                if loader.digest(path) != pin:
                    raise ValueError('Spatial host deployment identity changed.')
            runtime=self.executable.with_name('d3d9on12.dll')
            self.leases.enter_context(file_lease(runtime))
            if loader.digest(runtime)not in(SOURCE_ON12,TEMPORAL_ON12,MAILBOX_ON12,MAILBOX_CACHED_ON12,MAILBOX_WRITE_ONLY_ON12,MAILBOX_NONINDEXED_ON12,MAILBOX_REJECTION_ON12,MAILBOX_INSTANCE_ON12,MAILBOX_INSTANCE_CONTENT_ON12,MAILBOX_AUTOGEN_ON12,MAILBOX_ATLAS_ON12,MAILBOX_ALPHA_SNAPSHOT_ON12,MAILBOX_ZERO_ALPHA_ON12,MAILBOX_UPLOAD_ON12,MAILBOX_FIFO_ON12,MAILBOX_SIMD_ON12,MAILBOX_RECEIPT_ON12,MAILBOX_DEFERRED_ON12,MAILBOX_MATERIAL_ON12,MAILBOX_QUEUE4096_ON12,MAILBOX_PLACEMENT_FAST_ON12,MAILBOX_COMPILED_POSE_ON12,MAILBOX_DIRECT_POSE_ON12,MAILBOX_COLOUR_ON12,MAILBOX_GRADED_ON12,MAILBOX_CAMERA_ON12,MAILBOX_PARTICLE_SCALE_ON12,MAILBOX_PARTICLE_NAN_ON12,MAILBOX_PARTICLE_CAP_ON12,MAILBOX_PARTICLE_NONFINITE_ON12,MAILBOX_WATER_ZERO_ON12,MAILBOX_PIN_PRUNE_ON12,MAILBOX_PSO_TRIM_ON12,MAILBOX_PRESENTATION_ON12,PRODUCT_LOCKED_ON12,PRODUCT_NO_LOADING_ON12,PRODUCT_READY_ON12,PRODUCT_ON12):raise ValueError('Spatial host runtime identity changed.')
            verify_build(self.directory)
            self.prepared = True
        except BaseException:
            self.close()
            raise

    def observe(self, owned):
        if self.initialized:
            return
        if not self.prepared or owned.executable != self.executable:
            raise RuntimeError('Spatial host is not prepared for this owned process.')
        try:
            raw, _ = recover._read(self.case / 'water-probe-live.private.json', 32768)
        except FileNotFoundError:
            return
        report = json.loads(raw)
        if not report.get('snapshot_done'):
            return
        if (report.get('failure') != 0 or report.get('attached') is not True or report.get('on12_query_hr') != 0
                or report.get('snapshot_once') is not True or report.get('hooks_detached') is not True
                or report.get('pow_cap_requested') is not False or report.get('caps_applied') != 0):
            raise RuntimeError('Spatial host requires the fully detached read-only On12 water observer.')
        receipt = loader._invoke_fixed(owned, self.directory / DLL, self.config, self.protocol)
        receipt.update(format='s7-on12-spatial-init-v1', dll_sha256=self.build['files'][DLL], water_hooks_detached=True)
        recover._write_new(self.case / 'on12-spatial-initialized.private.json', json.dumps(receipt, indent=2).encode())
        self.initialized = True

    def close(self):
        self.prepared = False
        self.leases.close()


def gpu(build, package, output, runtime=None):
    from . import dxwrapper, on12_runtime
    directory, manifest = verify_build(build)
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir():
        raise ValueError('Use a fresh GPU-fixture output below work/.')
    local = None
    if runtime is not None:
        local, local_manifest, _ = on12_runtime.verify_build(runtime)
        on12_runtime.validate_runtime()
        allowed={'water-worker':(SOURCE_ON12,),'temporal-worker':(TEMPORAL_ON12,),'mailbox-worker':(MAILBOX_ON12,MAILBOX_CACHED_ON12,MAILBOX_WRITE_ONLY_ON12,MAILBOX_NONINDEXED_ON12,MAILBOX_REJECTION_ON12,MAILBOX_INSTANCE_ON12,MAILBOX_INSTANCE_CONTENT_ON12,MAILBOX_AUTOGEN_ON12,MAILBOX_ATLAS_ON12,MAILBOX_ALPHA_SNAPSHOT_ON12,MAILBOX_ZERO_ALPHA_ON12,MAILBOX_UPLOAD_ON12,MAILBOX_FIFO_ON12,MAILBOX_SIMD_ON12,MAILBOX_RECEIPT_ON12,MAILBOX_DEFERRED_ON12,MAILBOX_MATERIAL_ON12,MAILBOX_QUEUE4096_ON12,MAILBOX_PLACEMENT_FAST_ON12,MAILBOX_COMPILED_POSE_ON12,MAILBOX_DIRECT_POSE_ON12,MAILBOX_COLOUR_ON12,MAILBOX_GRADED_ON12,MAILBOX_CAMERA_ON12,MAILBOX_PARTICLE_SCALE_ON12,MAILBOX_PARTICLE_NAN_ON12,MAILBOX_PARTICLE_CAP_ON12,MAILBOX_PARTICLE_NONFINITE_ON12,MAILBOX_WATER_ZERO_ON12,MAILBOX_PIN_PRUNE_ON12,MAILBOX_PSO_TRIM_ON12,MAILBOX_PRESENTATION_ON12),'product':(PRODUCT_LOCKED_ON12,PRODUCT_NO_LOADING_ON12,PRODUCT_READY_ON12,PRODUCT_ON12)}
        if local_manifest['files']['d3d9on12.dll'] not in allowed.get(local_manifest['variant'],()):
            raise ValueError('Use the exact admitted source runtime for spatial GPU tests.')
    payload = {name: dxwrapper.artifacts(package, mode) for name, mode in
               (('native', 'dxwrapper-d3d9'), ('windows-on12', 'dxwrapper-d3d9on12'))}
    if local is not None:
        payload['local-on12'] = dxwrapper.artifacts(package, 'dxwrapper-d3d9on12')
    recover._no_games()
    output.mkdir()
    recover._write_new(output / MANIFEST, json.dumps(manifest, indent=2).encode())
    results = []
    for label, files in payload.items():
        recover._no_games()
        case = output / label
        case.mkdir()
        verify_build(directory)
        for name in ('on12_spatial_gpu.exe', 'on12_spatial_pass.hlsl','on12_temporal.hlsl','on12_temporal_camera.hlsl'):
            shutil.copyfile(directory / name, case / name)
            if loader.digest(case / name) != manifest['files'][name]:
                raise RuntimeError('Spatial GPU fixture changed during copying.')
        for name, raw in files.items():
            if name == 'dxwrapper.ini':
                raw = raw.replace(b'IncludeProcess=Settlers7R.exe', b'IncludeProcess=on12_spatial_gpu.exe')
            recover._write_new(case / name, raw)
        expected = WINDOWS_ON12
        if label == 'local-on12':
            expected = local_manifest['files']['d3d9on12.dll']
            for name in on12_runtime.PAYLOAD:
                if on12_runtime.build.digest(local / name) != local_manifest['files'][name]:
                    raise RuntimeError('Local On12 payload changed.')
                shutil.copyfile(local / name, case / name)
        done = subprocess.run([str(case / 'on12_spatial_gpu.exe'), expected, 'native' if label == 'native' else 'on12'],
                              cwd=case, capture_output=True, timeout=45, creationflags=subprocess.CREATE_NO_WINDOW)
        result = dict(case=label, exit_code=done.returncode, stdout=done.stdout.decode(errors='replace'),
                      stderr=done.stderr.decode(errors='replace'), synthetic_only=True)
        results.append(result)
        recover._atomic(output / 'result.private.json', json.dumps(results, indent=2).encode())
        print(json.dumps(result), flush=True)
        if done.returncode:
            raise RuntimeError('Native On12 spatial GPU fixture failed; retain the diagnostic output.')
        parsed = json.loads(result['stdout'])
        if parsed.get('passed') is not True or parsed.get('synthetic_only') is not True:
            raise RuntimeError('Invalid spatial GPU result.')
        if label!='native' and any(parsed.get(k)is not True for k in('temporal_handoff','geometry_motion_handoff','scene_temporal_handoff')):
            raise RuntimeError('The D3D9 temporal resource handoff was not verified.')
    return results


def projection_gpu(build,package,output,runtime):
    """Compare ordered D3D9 projection jitter with an independent shader reference."""
    from . import dxwrapper,on12_runtime
    directory,manifest=verify_build(build)
    local,local_manifest,_=on12_runtime.verify_build(runtime)
    admitted={'water-worker':(SOURCE_ON12,),'mailbox-worker':(MAILBOX_ON12,MAILBOX_ALPHA_SNAPSHOT_ON12,MAILBOX_ZERO_ALPHA_ON12,MAILBOX_UPLOAD_ON12,MAILBOX_FIFO_ON12,MAILBOX_SIMD_ON12,MAILBOX_RECEIPT_ON12,MAILBOX_DEFERRED_ON12,MAILBOX_MATERIAL_ON12,MAILBOX_QUEUE4096_ON12,MAILBOX_PLACEMENT_FAST_ON12,MAILBOX_COMPILED_POSE_ON12,MAILBOX_DIRECT_POSE_ON12,MAILBOX_COLOUR_ON12,MAILBOX_GRADED_ON12,MAILBOX_CAMERA_ON12,MAILBOX_PARTICLE_SCALE_ON12,MAILBOX_PARTICLE_NAN_ON12,MAILBOX_PARTICLE_CAP_ON12,MAILBOX_PARTICLE_NONFINITE_ON12,MAILBOX_WATER_ZERO_ON12,MAILBOX_PIN_PRUNE_ON12,MAILBOX_PSO_TRIM_ON12,MAILBOX_PRESENTATION_ON12),'product':(PRODUCT_LOCKED_ON12,PRODUCT_NO_LOADING_ON12,PRODUCT_READY_ON12,PRODUCT_ON12)}
    if local_manifest['files']['d3d9on12.dll'] not in admitted.get(local_manifest['variant'],()):
        raise ValueError('Use the exact optimized source runtime for ordered projection tests.')
    output=recover.lab(output)
    if (output.exists() or not output.parent.is_dir() or output.is_relative_to(directory) or directory.is_relative_to(output)
            or output.is_relative_to(local) or local.is_relative_to(output)):
        raise ValueError('Use a fresh separate projection test directory below work/.')
    on12_runtime.validate_runtime();recover._no_games()
    payload=dxwrapper.artifacts(package,'dxwrapper-d3d9on12')
    output.mkdir()
    executable='on12_projection_jitter_gpu.exe'
    shutil.copyfile(directory/executable,output/executable)
    if loader.digest(output/executable)!=manifest['files'][executable]:raise RuntimeError('Projection test binary changed.')
    for name,raw in payload.items():
        if name=='dxwrapper.ini':raw=raw.replace(b'IncludeProcess=Settlers7R.exe',b'IncludeProcess='+executable.encode())
        recover._write_new(output/name,raw)
    for name in on12_runtime.PAYLOAD:
        shutil.copyfile(local/name,output/name)
        if loader.digest(output/name)!=local_manifest['files'][name]:raise RuntimeError('Projection runtime changed.')
    verify_build(directory);on12_runtime.verify_build(local);recover._no_games()
    done=subprocess.run([str(output/executable),local_manifest['files']['d3d9on12.dll']],cwd=output,capture_output=True,timeout=45,creationflags=subprocess.CREATE_NO_WINDOW)
    result=dict(exit_code=done.returncode,stdout=done.stdout.decode(errors='replace'),stderr=done.stderr.decode(errors='replace'),synthetic_only=True,game_taa_enabled=False)
    recover._write_new(output/'result.private.json',json.dumps(result,indent=2).encode())
    print(json.dumps(result),flush=True)
    if done.returncode:raise RuntimeError('Ordered projection GPU test failed.')
    parsed=json.loads(result['stdout'])
    if any(parsed.get(name)is not True for name in ('passed','synthetic_only','ordered_projection','decal_projections_verified','reference_matched','ui_unchanged','shadow_unchanged','logical_constants_unchanged','stateblock_restored')):
        raise RuntimeError('Unexpected ordered projection GPU result.')
    if parsed.get('sdk_jitter_phases')!=18 or parsed.get('sdk_phase_frames')!=18:
        raise RuntimeError('SDK projection phase coverage was not verified.')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', type=Path, required=True)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--projection-only',action='store_true',help='Explicit ordered projection GPU conformance; requires --runtime.')
    args = parser.parse_args()
    if args.projection_only:
        if args.runtime is None:parser.error('--projection-only requires --runtime')
        projection_gpu(args.build,args.package,args.output,args.runtime)
    else:gpu(args.build, args.package, args.output, args.runtime)


if __name__ == '__main__':
    main()
