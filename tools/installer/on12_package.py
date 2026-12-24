"""Assemble the On12 payload (``Launcher/On12``) from verified builds.

    python tools/installer/on12_package.py <output> --runtime <build> --host <build>
        --worker <build> --probe <build> --dxwrapper <release>

Every binary comes from a build directory with a manifest; the payload manifest
pins every file. Its own SHA-256 must be added to
``on12_pipeline.QUALIFIED_PAYLOADS`` only after the qualification in
docs/ON12-PRODUCT-INTEGRATION.md. No game data and no DLSS/dxbcSigner file is
ever copied.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

REPOSITORY = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import on12_pipeline as on12

GENERATOR_SOURCES = (
    'tools/graphics_lab/recover.py', 'tools/graphics_lab/on12_motion_scene.py',
    'tools/graphics_lab/on12_reactive_sources.py', 'tools/graphics_lab/on12_motion_assets.py',
    'tools/graphics_lab/on12_motion_program.py', 'tools/graphics_lab/on12_motion_pixel.py',
    'tools/graphics_lab/on12_previous_source.py', 'tools/graphics_lab/on12_alpha_history_program.py',
    'tools/graphics_lab/on12_pose_constants.py', 'tools/graphics_lab/on12_colour_motion.py',
    'tools/material_shaders/__init__.py', 'tools/material_shaders/inventory.py',
    'tools/material_shaders/shaderlib.py', 'tools/material_shaders/bytecode.py',
    'tools/material_shaders/semantics.py', 'tools/shadow_detail/profile_guard.py', 'tools/lan/bba.py')
FORBIDDEN = ('dxbcsigner', 'nvngx', 'dlss')


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def manifest_files(build, name):
    value = json.loads((Path(build) / name).read_text(encoding='utf-8-sig'))
    return value['files'], value


def build(output, *, runtime, host, worker, probe, dxwrapper):
    output = Path(output)
    if output.exists():
        raise ValueError('Use a fresh payload directory.')
    runtime_files, runtime_manifest = manifest_files(runtime, 'on12-runtime-build.json')
    if runtime_manifest['variant'] != 'product' or 'dxbcSigner.dll' in runtime_files:
        raise ValueError('The payload needs the product runtime variant.')
    host_files, _ = manifest_files(host, 'on12-spatial-build.json')
    worker_files, worker_manifest = manifest_files(worker, 'on12-product-worker-build.json')
    if worker_manifest.get('dlss') is not False:
        raise ValueError('The payload needs the release worker without DLSS.')
    probe_files, _ = manifest_files(probe, 'on12-compat-probe-build.json')
    sources = {
        on12.RUNTIME: (Path(runtime) / 'd3d9on12.dll', runtime_files['d3d9on12.dll']),
        on12.HOST: (Path(host) / on12.HOST, host_files[on12.HOST]),
        on12.WORKER: (Path(worker) / on12.WORKER, worker_files[on12.WORKER]),
        on12.PROBE: (Path(probe) / on12.PROBE, probe_files[on12.PROBE]),
        on12.STUB: (Path(dxwrapper) / 'Stub/d3d9.dll', on12.STUB_SHA256),
        on12.WRAPPER: (Path(dxwrapper) / 'dxwrapper.dll', on12.WRAPPER_SHA256),
        'Licenses/D3D9On12-LICENSE.txt': (Path(runtime) / 'sources/D3D9On12/LICENSE', None),
        'Licenses/D3D12TranslationLayer-LICENSE.txt': (Path(runtime) / 'sources/D3D12TranslationLayer/LICENSE', None),
        'Licenses/DirectX-Headers-LICENSE.txt': (Path(runtime) / 'sources/DirectX-Headers/LICENSE', None),
        'Licenses/dxwrapper-License.txt': (Path(dxwrapper) / 'License.txt', None),
        'Licenses/AMD-FidelityFX-LICENSE.txt': (Path(worker) / 'AMD-FSR-LICENSE.txt', worker_files['AMD-FSR-LICENSE.txt']),
    }
    for name in on12.FFX:
        sources[name] = (Path(worker) / name, worker_files[name])
    sources[on12.GENERATOR + '/generate.py'] = (REPOSITORY / 'tools/installer/on12_generate.py', None)
    for name in GENERATOR_SOURCES:
        sources[on12.GENERATOR + '/' + name] = (REPOSITORY / name, None)
    files = {}
    output.mkdir(parents=True)
    for name, (source, pin) in sources.items():
        if pin is not None and digest(source) != pin:
            raise ValueError(f'{name} differs from its build manifest.')
        if any(word in name.lower() for word in FORBIDDEN):
            raise ValueError(f'{name} must not be shipped.')
        target = output / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
        files[name] = digest(target)
    limiter = dict(frame_limiter=True) if 'on12_frame_limiter.h' in host_files else {}
    # The FSR version choice needs a host and a worker built from the same wire header.
    wire = 'on12_reconstruction_worker_protocol.h'
    choice = (dict(upscaler_choice=True) if 'on12_fsr_selection.h' in worker_files
              and host_files.get(wire, '') == worker_files.get(wire) else {})
    raw = json.dumps(dict(format=on12.FORMAT, **limiter, **choice, files=dict(sorted(files.items()))), indent=2).encode('utf-8')
    (output / on12.MANIFEST).write_bytes(raw)
    return hashlib.sha256(raw).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('output', type=Path)
    for name in ('runtime', 'host', 'worker', 'probe', 'dxwrapper'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    pin = build(args.output, runtime=args.runtime, host=args.host, worker=args.worker,
                probe=args.probe, dxwrapper=args.dxwrapper)
    print(json.dumps({'payload': str(args.output), 'manifest_sha256': pin}))


if __name__ == '__main__':
    main()
