"""Freeze and package a native portable DLSS test; never starts GPU work."""
import argparse
from contextlib import ExitStack
import json
from pathlib import Path
import shutil

from . import on12_dlss as dlss, recover
from .capture_bootstrap import digest

SOURCE = recover.ROOT / 'native/on12_dlss_kit.cpp'
BUILDER = recover.ROOT / 'native/on12_dlss_kit_build.ps1'
MANIFEST = 'on12-dlss-kit-build.json'
PAYLOADS = {'on12_dlss_gpu.exe': 'on12_dlss_gpu.exe',
            'nvngx_dlss.dll': 'sdk/lib/Windows_x86_64/rel/nvngx_dlss.dll',
            'NVIDIA-DLSS-LICENSE.txt': 'sdk/LICENSE.txt'}


def header(pins):
    return ('#pragma once\nstruct PayloadPin{const wchar_t* name;const char* sha256;};\n'
            'inline constexpr PayloadPin PayloadPins[]{\n' +
            ''.join('    {L"' + name + '","' + pins[name] + '"},\n' for name in PAYLOADS) + '};\n').encode()


def freeze(dlss_build, output):
    build, metadata = dlss.verify_build(dlss_build)
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir():
        raise ValueError('Use a fresh native test build below work/.')
    inputs = {name: (build / source, metadata['files'][source]) for name, source in PAYLOADS.items()}
    inputs.update({SOURCE.name: (SOURCE, digest(SOURCE)), BUILDER.name: (BUILDER, digest(BUILDER))})
    from .load_hook import file_lease
    with ExitStack() as leases:
        for path, pin in inputs.values():
            leases.enter_context(file_lease(path))
            if digest(path) != pin:
                raise ValueError('A portable DLSS test input changed.')
        output.mkdir()
        for name, (path, pin) in inputs.items():
            shutil.copyfile(path, output / name)
            if digest(output / name) != pin:
                raise RuntimeError('A portable test payload changed while copying.')
        pins = {name: pin for name, (_, pin) in inputs.items()}
        (output / 'on12_dlss_kit_pins.h').write_bytes(header(pins))
        pins['on12_dlss_kit_pins.h'] = digest(output / 'on12_dlss_kit_pins.h')
        value = dict(format='s7-dlss-kit-inputs-v1', dlss_build=build.relative_to(recover.ROOT).as_posix(),
                     files=pins, prepare_sha256=digest(Path(__file__)))
        (output / 'inputs.private.json').write_text(json.dumps(value, indent=2), encoding='utf-8')
    return dict(frozen=True, gpu_created=False, sdk_executed=False)


def inputs(build):
    build = recover.lab(build)
    value = json.loads(recover._read(build / 'inputs.private.json', 16384)[0])
    if (not isinstance(value, dict) or set(value) != {'format', 'dlss_build', 'files', 'prepare_sha256'}
            or value['format'] != 's7-dlss-kit-inputs-v1' or value['prepare_sha256'] != digest(Path(__file__))
            or set(value['files']) != {*PAYLOADS, SOURCE.name, BUILDER.name, 'on12_dlss_kit_pins.h'}):
        raise ValueError('Unknown portable DLSS test input set.')
    dependency, metadata = dlss.verify_build(recover.ROOT / value['dlss_build'])
    for name, pin in value['files'].items():
        if digest(build / name) != pin:
            raise ValueError('Portable DLSS test input changed.')
    for name, source in PAYLOADS.items():
        if value['files'][name] != metadata['files'][source]:
            raise ValueError('Portable test dependency differs from the verified DLSS build.')
    if (digest(SOURCE) != value['files'][SOURCE.name] or digest(BUILDER) != value['files'][BUILDER.name]
            or (build / 'on12_dlss_kit_pins.h').read_bytes() != header(value['files'])):
        raise ValueError('Portable test source or embedded payload pins changed.')
    return build, value


def finish(build):
    build, value = inputs(build)
    if (build / MANIFEST).exists() or dlss.sdk.pe_machine(build / 'Test-DLSS.exe') != 0x8664:
        raise ValueError('A fresh x64 native test launcher is required.')
    value = {**value, 'format': 's7-dlss-kit-build-v1',
             'files': {**value['files'], 'Test-DLSS.exe': digest(build / 'Test-DLSS.exe')}}
    (build / MANIFEST).write_text(json.dumps(value, indent=2), encoding='utf-8')
    return dict(prepared=True, gpu_created=False, sdk_executed=False)


def verify_build(build):
    build, source = inputs(build)
    value = json.loads(recover._read(build / MANIFEST, 16384)[0])
    expected = {**source, 'format': 's7-dlss-kit-build-v1',
                'files': {**source['files'], 'Test-DLSS.exe': digest(build / 'Test-DLSS.exe')}}
    if value != expected or dlss.sdk.pe_machine(build / 'Test-DLSS.exe') != 0x8664:
        raise ValueError('Unknown or changed native portable test build.')
    return build, value


def package(build, output):
    build, value = verify_build(build)
    output, packages = recover.plain(output), recover.plain(recover.ROOT / 'outputs')
    if output == packages or not output.is_relative_to(packages) or output.exists() or not output.parent.is_dir():
        raise ValueError('Use a fresh package directory below outputs/.')
    names = (*PAYLOADS, 'Test-DLSS.exe')
    from .load_hook import file_lease
    with ExitStack() as leases:
        for name in names:
            leases.enter_context(file_lease(build / name))
            if digest(build / name) != value['files'][name]:
                raise ValueError('A verified portable test payload changed.')
        output.mkdir()
        for name in names:
            shutil.copyfile(build / name, output / name)
            if digest(output / name) != value['files'][name]:
                raise RuntimeError('The packaged test payload changed while copying.')
        (output / 'START-HERE.txt').write_text(
            'WePlay Community - DLSS GPU-Test\n\n'
            'Den gesamten Ordner auf den RTX-Rechner kopieren und Test-DLSS.exe starten.\n'
            'Kein Spiel, Python, Compiler oder Administratorzugriff erforderlich.\n'
            'Vor dem GPU-Test bitte laufende Spiele beenden.\n\n'
            'Das Ergebnis steht im neuen Unterordner results/.../result.json.\n'
            'Nur status=inference_verified bestaetigt vier berechnete DLSS-Bilder.\n'
            'no_nvidia_adapter und dlss_unavailable sind kein erfolgreicher DLSS-Test.\n'
            'Bei mehreren NVIDIA-Karten: Test-DLSS.exe --adapter-luid ZAHL\n'
            'Die verfuegbaren Kennungen stehen unter results/.../adapters.json.\n'
            'Nur Paketdateien pruefen: Test-DLSS.exe --verify-only\n\n'
            'Es werden nur synthetische Bilder getestet, keine Spielprofile oder\n'
            'Spielstaende gelesen. Es erfolgt kein automatischer Upload. Dieser Test\n'
            'belegt GPU-Ausfuehrung und Bildantwort, keine vollstaendige Spielbildqualitaet.\n\n'
            'This software contains source code provided by NVIDIA Corporation.\n'
            'NVIDIA terms: see NVIDIA-DLSS-LICENSE.txt.\n'
            'Test sources: https://github.com/R4nd0/Settlers-7-WePlay-Edition\n', encoding='utf-8')
        manifest = dict(format='s7-dlss-portable-test-v2', sdk_commit=dlss.sdk.DLSS_COMMIT,
                        files={name: digest(output / name) for name in (*names, 'START-HERE.txt')},
                        launcher_source_sha256=value['files'][SOURCE.name],
                        synthetic_only=True, inference_required=True)
        (output / 'test-package.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    return dict(prepared=True, output=str(output), gpu_created=False, sdk_executed=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--freeze', action='store_true'); action.add_argument('--finish', action='store_true'); action.add_argument('--package', action='store_true')
    parser.add_argument('--dlss-build'); parser.add_argument('--build'); parser.add_argument('--output', required=True)
    args = parser.parse_args()
    if args.freeze:
        if not args.dlss_build or args.build: parser.error('--freeze needs --dlss-build only')
        result = freeze(args.dlss_build, args.output)
    elif args.finish:
        if args.dlss_build or args.build: parser.error('--finish only needs --output')
        result = finish(args.output)
    else:
        if not args.build or args.dlss_build: parser.error('--package needs --build only')
        result = package(args.build, args.output)
    print(json.dumps(result))


if __name__ == '__main__':
    main()
