"""Fetch immutable official reconstruction SDK dependencies below work/."""
import argparse
import hashlib
import json
import struct
import urllib.request

from . import recover

AMD_REPOSITORY = 'GPUOpen-LibrariesAndSDKs/FidelityFX-SDK'
AMD_COMMIT = '7539ae8b6568ad29ed78a753404351daf3b5cca7'
AMD_FILES = {
    'Kits/FidelityFX/api/include/ffx_api.h': ('d351c168edad86d0f7851bfd8ff5eb77be3667f0', 10848),
    'Kits/FidelityFX/api/include/ffx_api_types.h': ('380c4c0a1bcc7eb9bb4097f1046de886f9f4c587', 13637),
    'Kits/FidelityFX/api/include/ffx_api_loader.h': ('ac05ec4bbd5d338643825d81c0ffccd5fbbd1c3e', 2977),
    'Kits/FidelityFX/api/include/dx12/ffx_api_dx12.h': ('1b711807c597630f4a8d2dfa2572a845c069829a', 11323),
    'Kits/FidelityFX/upscalers/include/ffx_upscale.h': ('9d4a3e5f6c60cf601c42bfb9953c6e1a1a481891', 19576),
    'Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll': ('f1afee09dd3bcded005c722b1e94befb3ee3f9e6', 39184),
    'Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll': ('6d01d9f52c412fc336350f04e948eb1bee196a38', 57664272),
    'Kits/FidelityFX/docs/license.md': ('aef7adddbcf121c1f7f1248fe97de0f7f7a3d719', 65770),
}
MANIFEST = 'reconstruction-amd-sdk.private.json'
# Frame generation (FSR FG 4.0 ML / FG 3.1.7 swapchain) from the same pinned SDK commit.
AMD_FG_FILES = {
    'Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll': ('445674331676665f18b5acd1b3c8621629cb0e75', 29679376),
    'Kits/FidelityFX/framegeneration/include/ffx_framegeneration.h': ('823a3b4720f10e03c1fcf6db2a85d7c60d846eac', 26606),
    'Kits/FidelityFX/framegeneration/include/ffx_framegeneration_api_types.h': ('e7e514ddb6666753de3b14f720d8e6774339b0b9', 4976),
    'Kits/FidelityFX/framegeneration/include/dx12/ffx_api_framegeneration_dx12.h': ('908b300183983b78f839598c274e2cfc0fdd8651', 10575),
}
FG_MANIFEST = 'reconstruction-amd-fg-sdk.private.json'
DLSS_REPOSITORY = 'NVIDIA/DLSS'
DLSS_COMMIT = '9981c6350dc58c0ce21f024fd65e31e851c31689'
DLSS_FILES = {
    'include/nvsdk_ngx.h': ('ae6b49174049eed69cc377b2fffd3c901651f764', 40289),
    'include/nvsdk_ngx_defs.h': ('807fa2475e90214f6846b9b4840be92e7bd66b5b', 44313),
    'include/nvsdk_ngx_params.h': ('014d9f4adec600ea3677947b7f98258da9f9c7fc', 7744),
    'include/nvsdk_ngx_helpers.h': ('e6a0f2581e1586240821afa7523a65a75654e847', 5317),
    'include/nvsdk_ngx_helpers_cuda.h': ('251ba9d5fcf0800bbc3fbb5e8870c61739c6d98a', 3593),
    'include/nvsdk_ngx_helpers_d3d.h': ('664f99d95d3f8375304dc558ec601a66635ade7b', 31976),
    'include/nvsdk_ngx_loader.h': ('13756a449673327b08dfc9e6715937636de4ca48', 13252),
    'include/nvsdk_ngx_standalone_common.h': ('e765305ff16f92714269410a76c2bac3ffdb76f8', 12985),
    'lib/Windows_x86_64/x64/nvsdk_ngx_s.lib': ('dc416cf7c8c863dd2b3f0edc5f701fcd85c3f4f9', 3782490),
    'lib/Windows_x86_64/rel/nvngx_dlss.dll': ('23c4672e4a31ef303e8f98ff4f0d146bd1718ccf', 58956912),
    'include/nvsdk_ngx_defs_dlssg.h': ('367a3a05c952e6de062797490979fd4616de83e2', 23208),
    'include/nvsdk_ngx_helpers_dlssg.h': ('45d7815ae1c0b79aa2fff88d543e6c5e22ebb8cf', 732),
    'include/nvsdk_ngx_helpers_dlssg_d3d.h': ('351245357a197aefb8c16189703ccc7656ded261', 17445),
    'include/nvsdk_ngx_params_dlssg.h': ('69c6715e28456380a92e658a482d243f6c96b43e', 6137),
    'lib/Windows_x86_64/rel/nvngx_dlssg.dll': ('71b8070cdced79e8df3414060337c84d91e38422', 7506544),
    'doc/DLSS_Programming_Guide_Release.pdf': ('2a7895c2692e6515900f6499d5228dd74987f81a', 6207258),
    'LICENSE.txt': ('80756566d773cdac55179c5ae16c4495df7f73b5', 26620),
}
DLSS_MANIFEST = 'reconstruction-dlss-sdk.private.json'


def fingerprints(path, expected_size):
    git = hashlib.sha1(f'blob {expected_size}\0'.encode()); sha = hashlib.sha256(); count = 0
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            count += len(block)
            if count > expected_size: raise ValueError('SDK file exceeds the official object size.')
            git.update(block); sha.update(block)
    if count != expected_size: raise ValueError('SDK file size differs from the official release.')
    return git.hexdigest(), sha.hexdigest()


def pe_machine(path):
    with path.open('rb') as stream:
        dos = stream.read(64)
        if len(dos) != 64 or dos[:2] != b'MZ': raise ValueError('SDK runtime is not a PE image.')
        offset = struct.unpack_from('<I', dos, 60)[0]
        if not 64 <= offset <= 1024 * 1024: raise ValueError('SDK runtime PE offset is invalid.')
        stream.seek(offset); raw = stream.read(6)
    if len(raw) != 6 or raw[:4] != b'PE\0\0': raise ValueError('SDK runtime PE header is invalid.')
    return struct.unpack_from('<H', raw, 4)[0]


def fetch_amd(output):
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir(): raise ValueError('Use a fresh SDK dependency directory below work/.')
    output.mkdir(); files = {}
    for name, (blob, size) in AMD_FILES.items():
        path = output / name; path.parent.mkdir(parents=True, exist_ok=True)
        url = f'https://raw.githubusercontent.com/{AMD_REPOSITORY}/{AMD_COMMIT}/{name}'
        request = urllib.request.Request(url, headers={'User-Agent': 'WePlay-Community-SDK-build'})
        with urllib.request.urlopen(request, timeout=30) as response, path.open('xb') as stream:
            count = 0
            for block in iter(lambda: response.read(1024 * 1024), b''):
                count += len(block)
                if count > size: raise ValueError('SDK download exceeds its pinned size.')
                stream.write(block)
        actual_blob, sha = fingerprints(path, size)
        if actual_blob != blob: raise ValueError('SDK download differs from the official Git object.')
        if name.endswith('.dll') and pe_machine(path) != 0x8664: raise ValueError('Use the official x64 SDK runtime.')
        files[name] = dict(git_blob=blob, bytes=size, sha256=sha)
    manifest = dict(format='s7-reconstruction-amd-sdk-v1', repository=AMD_REPOSITORY, commit=AMD_COMMIT, sdk_version='2.4.0', files=files)
    recover._write_new(output / MANIFEST, json.dumps(manifest, indent=2).encode()); return output


def verify_amd(directory):
    directory = recover.lab(directory); value = json.loads(recover._read(directory / MANIFEST, 16384)[0])
    if (not isinstance(value, dict) or set(value) != {'format', 'repository', 'commit', 'sdk_version', 'files'}
            or value['format'] != 's7-reconstruction-amd-sdk-v1' or value['repository'] != AMD_REPOSITORY
            or value['commit'] != AMD_COMMIT or value['sdk_version'] != '2.4.0'
            or not isinstance(value['files'], dict) or set(value['files']) != set(AMD_FILES)):
        raise ValueError('Unknown AMD reconstruction SDK dependency.')
    for name, (blob, size) in AMD_FILES.items():
        actual_blob, sha = fingerprints(directory / name, size)
        if actual_blob != blob or value['files'][name] != dict(git_blob=blob, bytes=size, sha256=sha):
            raise ValueError('Pinned AMD SDK source or runtime changed.')
        if name.endswith('.dll') and pe_machine(directory / name) != 0x8664: raise ValueError('SDK runtime architecture changed.')
    return directory, value


def fetch_amd_fg(output):
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir(): raise ValueError('Use a fresh SDK dependency directory below work/.')
    output.mkdir(); files = {}
    for name, (blob, size) in AMD_FG_FILES.items():
        path = output / name; path.parent.mkdir(parents=True, exist_ok=True)
        url = f'https://raw.githubusercontent.com/{AMD_REPOSITORY}/{AMD_COMMIT}/{name}'
        request = urllib.request.Request(url, headers={'User-Agent': 'WePlay-Community-SDK-build'})
        with urllib.request.urlopen(request, timeout=60) as response, path.open('xb') as stream:
            count = 0
            for block in iter(lambda: response.read(1024 * 1024), b''):
                count += len(block)
                if count > size: raise ValueError('SDK download exceeds its pinned size.')
                stream.write(block)
        actual_blob, sha = fingerprints(path, size)
        if actual_blob != blob: raise ValueError('SDK download differs from the official Git object.')
        if name.endswith('.dll') and pe_machine(path) != 0x8664: raise ValueError('Use the official x64 SDK runtime.')
        files[name] = dict(git_blob=blob, bytes=size, sha256=sha)
    manifest = dict(format='s7-reconstruction-amd-fg-sdk-v1', repository=AMD_REPOSITORY, commit=AMD_COMMIT, sdk_version='2.4.0', files=files)
    recover._write_new(output / FG_MANIFEST, json.dumps(manifest, indent=2).encode()); return output


def verify_amd_fg(directory):
    directory = recover.lab(directory); value = json.loads(recover._read(directory / FG_MANIFEST, 16384)[0])
    if (not isinstance(value, dict) or set(value) != {'format', 'repository', 'commit', 'sdk_version', 'files'}
            or value['format'] != 's7-reconstruction-amd-fg-sdk-v1' or value['repository'] != AMD_REPOSITORY
            or value['commit'] != AMD_COMMIT or value['sdk_version'] != '2.4.0'
            or not isinstance(value['files'], dict) or set(value['files']) != set(AMD_FG_FILES)):
        raise ValueError('Unknown AMD frame generation SDK dependency.')
    for name, (blob, size) in AMD_FG_FILES.items():
        actual_blob, sha = fingerprints(directory / name, size)
        if actual_blob != blob or value['files'][name] != dict(git_blob=blob, bytes=size, sha256=sha):
            raise ValueError('Pinned AMD frame generation source or runtime changed.')
        if name.endswith('.dll') and pe_machine(directory / name) != 0x8664: raise ValueError('SDK runtime architecture changed.')
    return directory, value


def fetch_dlss(output):
    output = recover.lab(output)
    if output.exists() or not output.parent.is_dir(): raise ValueError('Use a fresh SDK dependency directory below work/.')
    output.mkdir(); files = {}
    for name, (blob, size) in DLSS_FILES.items():
        path = output / name; path.parent.mkdir(parents=True, exist_ok=True)
        url = f'https://raw.githubusercontent.com/{DLSS_REPOSITORY}/{DLSS_COMMIT}/{name}'
        request = urllib.request.Request(url, headers={'User-Agent': 'WePlay-Community-SDK-build'})
        with urllib.request.urlopen(request, timeout=30) as response, path.open('xb') as stream:
            count = 0
            for block in iter(lambda: response.read(1024 * 1024), b''):
                count += len(block)
                if count > size: raise ValueError('SDK download exceeds its pinned size.')
                stream.write(block)
        actual_blob, sha = fingerprints(path, size)
        if actual_blob != blob: raise ValueError('SDK download differs from the official Git object.')
        if name.endswith('.dll') and pe_machine(path) != 0x8664: raise ValueError('Use the official x64 DLSS runtime.')
        files[name] = dict(git_blob=blob, bytes=size, sha256=sha)
    manifest = dict(format='s7-reconstruction-dlss-sdk-v1', repository=DLSS_REPOSITORY, commit=DLSS_COMMIT, sdk_version='310.9.16', files=files)
    recover._write_new(output / DLSS_MANIFEST, json.dumps(manifest, indent=2).encode()); return output


def verify_dlss(directory):
    directory = recover.lab(directory); value = json.loads(recover._read(directory / DLSS_MANIFEST, 16384)[0])
    if (not isinstance(value, dict) or set(value) != {'format', 'repository', 'commit', 'sdk_version', 'files'}
            or value['format'] != 's7-reconstruction-dlss-sdk-v1' or value['repository'] != DLSS_REPOSITORY
            or value['commit'] != DLSS_COMMIT or value['sdk_version'] != '310.9.16'
            or not isinstance(value['files'], dict) or set(value['files']) != set(DLSS_FILES)):
        raise ValueError('Unknown DLSS reconstruction SDK dependency.')
    for name, (blob, size) in DLSS_FILES.items():
        actual_blob, sha = fingerprints(directory / name, size)
        if actual_blob != blob or value['files'][name] != dict(git_blob=blob, bytes=size, sha256=sha):
            raise ValueError('Pinned DLSS SDK source or runtime changed.')
        if name.endswith('.dll') and pe_machine(directory / name) != 0x8664: raise ValueError('DLSS runtime architecture changed.')
    return directory, value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True); group.add_argument('--fetch-amd'); group.add_argument('--verify-amd'); group.add_argument('--fetch-dlss'); group.add_argument('--verify-dlss'); group.add_argument('--fetch-amd-fg'); group.add_argument('--verify-amd-fg'); args = parser.parse_args()
    if args.fetch_amd:
        directory = fetch_amd(args.fetch_amd); _, value = verify_amd(directory)
    elif args.verify_amd:
        directory, value = verify_amd(args.verify_amd)
    elif args.fetch_amd_fg:
        directory = fetch_amd_fg(args.fetch_amd_fg); _, value = verify_amd_fg(directory)
    elif args.verify_amd_fg:
        directory, value = verify_amd_fg(args.verify_amd_fg)
    elif args.fetch_dlss:
        directory = fetch_dlss(args.fetch_dlss); _, value = verify_dlss(directory)
    else:
        directory, value = verify_dlss(args.verify_dlss)
    print(json.dumps(dict(verified=True, sdk=value['sdk_version'], commit=value['commit'], files=len(value['files']), runtime_executed=False)))


if __name__ == '__main__': main()
