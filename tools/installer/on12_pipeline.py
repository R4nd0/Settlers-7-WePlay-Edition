"""On12 (experimental) graphics pipeline of the WePlay launcher.

D3D9 -> D3D9On12 (WePlay build, app-local) -> FSR reconstruction -> optional
AMD frame generation. See docs/ON12-PRODUCT-INTEGRATION.md for the license
decision, the lab chain this replaces and the qualification state.

The launcher calls, per game start:

1. ``payload(root)``: the pinned files under ``Launcher/On12`` (an unknown
   manifest exposes nothing).
2. ``compatibility(payload)``: the x86 probe creates a D3D9On12 device with the
   app-local runtime and the player's Windows ``d3d9.dll``. On failure the game
   starts with DXVK.
3. ``scene_inputs(root, payload)``: motion assets and reactive roles derived
   from the player's own ``Gfx.bba`` (cached; nothing derived from game data is
   shipped).
4. ``Session``: stages the renderer next to the game, attaches the scene DLL
   at startup, publishes the settings before the world loads, starts
   and reconnects the x64 FSR/FG worker, and removes every file it created when
   the game ends. It never stops the game.

No lab switch, environment override or diagnostic capture is used; the only
files written while the game runs are the host's control/state files in
``LocalData/On12Session``, deleted at the end.
"""
from __future__ import annotations

import contextlib
import ctypes as C
from ctypes import wintypes as W
import hashlib
import json
import math
import os
from pathlib import Path
import queue
import re
import secrets
import shutil
import struct
import subprocess
import sys
import threading
import time

DIRECTORY = 'Launcher/On12'
PACKAGE_DIRECTORY = 'Payload/On12'  # in the release package; installed to DIRECTORY
MANIFEST = 'on12-payload.json'
FORMAT = 's7-on12-payload-v1'
SESSION = 'LocalData/On12Session'
CACHE = 'LocalData/On12'
JOURNAL = 'LocalData/on12-renderer.json'
LAST_START = 'last-start.json'  # in CACHE

STUB = 'dxwrapper-d3d9.dll'          # deployed as d3d9.dll
WRAPPER = 'dxwrapper.dll'
RUNTIME = 'd3d9on12.dll'
# The lab's water observer (WePlayWaterOn12Probe.dll) is not shipped: the water
# fix lives in the runtime (On12WaterCompat), and the observer only verified it
# by writing shader copies.
HOST = 'WePlayOn12SpatialLab.dll'
WORKER = 'on12_reconstruction_worker.exe'
FFX = ('amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll',
       'amd_fidelityfx_framegeneration_dx12.dll')
PROBE = 'on12_compat_probe.exe'
# Only in payloads with "dlss" in the manifest (docs/ON12-ALL-GPUS.md).
DLSS = ('nvngx_dlss.dll', 'nvngx_dlssg.dll', 'Licenses/NVIDIA-DLSS-LICENSE.txt')
GENERATOR = 'Generator'
LICENSES = ('Licenses/D3D9On12-LICENSE.txt', 'Licenses/D3D12TranslationLayer-LICENSE.txt',
            'Licenses/DirectX-Headers-LICENSE.txt', 'Licenses/dxwrapper-License.txt',
            'Licenses/AMD-FidelityFX-LICENSE.txt')
# Optional remaster data (docs/REMASTER-PACKAGE.md): the payload's table of parts and its own pictures.
REMASTER_TABLE, REMASTER_OWN = GENERATOR + '/remaster.json', GENERATOR + '/data/'
REMASTER_STATE = 'remaster.json'  # in CACHE: what was built, how long it took, and why a part is missing
REMASTER_TRIES = 3                # starts that repeat a failed part by themselves; the player can always repeat it
MOTION, MOTION_STATE = 'motion.bin', 'scene-inputs.json'
MOTION_FILES = dict(motion='motion-native-assets.bin', reactive='reactive-sources.bin')
MOTION_SECONDS = 8                # its share of the progress; its generator tells no steps
DATA_LOCK = 'data.lock'
TICK = .2                         # seconds between two looks at the generators
STANDSTILL = 300                  # seconds in which no process of a generator worked at all
BINARIES = (STUB, WRAPPER, RUNTIME, HOST, WORKER, *FFX, PROBE)
DEPLOYED = {'d3d9.dll': STUB, 'dxwrapper.dll': WRAPPER, 'd3d9on12.dll': RUNTIME, 'dxwrapper.ini': None}

# Pinned dxwrapper 1.9.8700.25 release (docs/graphics/DX9-LOOKS.md).
STUB_SHA256 = 'b8b878e29c2931d6a8d064665c4c93edb28a0105152e7247f8f543c1603985c3'
WRAPPER_SHA256 = '23a2889e0785a02f17f1ee764254bf22b937fc5bdc6ed6374201a9f50cc7b43d'
DXVK_SHA256 = '265888c31ca78dffa290c39cb7e50bfb02762590e41927906e46fb32f01497fa'
ORIGINAL_EDITIONS = (
    '4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f',
    '8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410',
    '76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab')
# Manifest SHA-256 values of qualified payloads. Populated only after the
# game and package qualification of docs/ON12-PRODUCT-INTEGRATION.md.
QUALIFIED_PAYLOADS = {
    # Runtime 82229291, host -03, product worker; qualified 2026-12-05 (clean
    # install, launcher save + play per edition, combined three-host final-11).
    'c1b18356d3e8fdc7c90a808212531ad84d9578d8fdecd8bd4985034474e0e4b5',
    # Host 9aa3a300 (jitter hold on a still camera, 1f11f5a) and worker 699ef36d
    # (FSR without auto-exposure, 5d1f740); runtime and probe unchanged. Lab
    # 2026-12-05: 0.0005 % flickering pixels paused with FG, user-confirmed calm.
    '4d15986cbf0fe4d89468b8c6170038b1413c59c9584d97d61086f8a6085ab108',
    # Host 0643bbcb: the same host source, now also accepting the apphelp.dll of Windows 11 10.0.26100.9549
    # (the single pinned apphelp build made the start fail with code 105). Rebuilt on this PC; owner approved 2026-12-15.
    '0fd1850d39c584eca88f0a777052f4ac91bc3034de44c22baf57fa3294bb55e2',
    # Host f268607f: apphelp.dll is trusted as a catalog-signed Windows system file instead of one hash per Windows build
    # (windows_system_file.h); built from the rc4.18-dev.13 source at <release worktree>/work/on12-host-dev13 with
    # native/on12_spatial_build.ps1. Every other file as in 0fd1850d. Not run in a game when measured; owner approved 2026-12-16.
    'a566838b48c7c143397aacf22231a72e32ab8d1b99b490e36186877d9b0f45be',
    # Host 26574479: a lost Direct3D device (Windows security prompt, lock screen) no longer fails the game's Reset in the
    # mailbox flush wait, and every refused Reset records its stage (failure 601..607) in the live report (a5b989f);
    # built at <release worktree>/work/on12-host-reset1. Every other file as in a566838b. Not run in a game when
    # measured; owner approved 2026-12-17.
    'c2751ee64873a440468b8f2e58a754ed0f6e558c2ee24737c408294ade2d6a63',
    # D3D12 remaster: own host, patched D3D9On12, FSR libraries and the generators that make the ten data parts from the
    # player's own game (docs/REMASTER-PACKAGE.md). One PC with an AMD card, all three editions; crossplay room-r3 and
    # gold-r4c. Owner approved in chat 2026-12-26 for the development release.
    'd1369ea30504eb1927505c5d86f8aed630db1c38fcee3e67ff4f3047c4e3b143',
    # Host 8853c6b0: dissolving objects ask for no motion of their own, the picture stays whole while the camera turns or
    # zooms (docs/REMASTER-LOD.md). Every other file as in d1369ea3. Owner approved 2026-12-26 for rc4.21-dev.2.
    '46966776bc7675b17f434817e878f57235a029376cc4c98e3aa1fec442421708',
    # Host 286809b9, worker 2311928f, two generator sources (d8e91181): light behind fog, smoke and falls, near rock,
    # goods in generated frames, pebbles, calmer surfaces. Owner approved the release rc4.21-dev.3 on 2026-12-26.
    'a074b5f4365c089bf85182e41c5997cc16855eff931a8380c51a91232d026496',
    # Host 76d29ee3, worker 3dc10efd, runtime 7a44bfba (cheaper draws), two generator sources: less time per frame, picture
    # complete from the first frames, relief for weak cards, calmer rock and water. Owner approved the release rc4.21-dev.4 on 2026-12-27.
    '37b56792cb2f92b61b4a39c9d815c675593b0c153cf74c3f6086da487766c08f',
    # Host 0639e3b0: leaves out dxwrapper's write into freed surfaces while the device closes (on12_wrapper_teardown.h).
    # Every other file as in 37b56792. Owner approved the release rc4.21-dev.5 on 2026-12-27.
    '132820678ba483ae69145581de0de6c33c36020aca09dbcc37a810d82b000af5',
    # Host 5d3edb26, worker and generators of main 2ea7c666: NVIDIA DLSS 310.9.16 for RTX cards (signed, unmodified), calmer and sharper
    # picture, lighter shade, water at dusk and in rain. Owner approved the payload for rc4.22-dev.1 in chat on 2026-12-28.
    'a7be5fa85a70315bc6bd8f336b04d23bf794a9230e7b1b69c1ba96f4d2c58202',
}
# Generated from Gfx.bba with high shader quality: identical for Gold, Ubisoft
# History and Steam History, and for the ATI/ATIx/NV flavours (measured).
SCENE_SHA256 = {'motion': '24e06c245c6bef67f1e72b2060d56bfec2ec1f062909e7dfa486f4454bb572c5',
                'reactive': 'bae281b7abe0c4c304c40047e86e96b57125904c66b1ab761dbb7ea9d6ba189d'}
FLAVOR = 'ATI_High'

FG_MODES = {'off': 0, 'on': 1, 'auto': 2}
UPSCALE = {'native': (1, 1), 'quality': (2, 3), 'performance': (1, 2)}
SETTLE_SECONDS = 0.3  # a new window size must last this long before its worker starts
SETTINGS = {'frame_generation': 'auto', 'upscale': 'quality'}
REMASTER_DEFAULT = 'full'
# FSR version (docs/ON12-ALL-GPUS.md): auto takes the best one this PC can run; a
# named one falls back the same way. The key is absent for auto, so older
# launchers still read these settings. With a DLSS payload auto takes DLSS first:
# one runtime for every RTX card, NVIDIA picks the model; other cards get FSR.
UPSCALERS = ('auto', 'fsr41', 'fsr31', 'fsr23')
# Remaster (docs/REMASTER-PACKAGE.md): {level: {switch file: (value, data files it needs)}}.
# The remaster belongs to this mode: settings without a level mean Full, and Off is stored as such (rc4.21-dev.4;
# before, an absent key meant Off). The interface fill of ultrawide screens is stored as an absent key when off.
REMASTER = {level: {
    'on12-material.private.command': (material, ('on12-materials.private.bin', 'on12-material-rock.private.bin',
                                          'on12-material-grass.private.bin', 'on12-material-soil.private.bin',
                                          'on12-material-classes.private.bin', 'on12-material-surfaces.private.bin')),
    'on12-water.private.command': (water, ('on12-water-programs.private.bin', 'on12-water-detail.private.bin')),
    'on12-foliage.private.command': (plants, ('on12-foliage-programs.private.bin',)),
    'on12-roads.private.command': (roads, ('on12-roads-programs.private.bin', 'on12-roads-detail.private.bin')),
    'on12-farground.private.command': (far, ('on12-farground-programs.private.bin', 'on12-farground-land.private.bin')),
    'on12-effects.private.command': (effects, ('on12-effects-programs.private.bin',)),
    'on12-units.private.command': (units, ('on12-units-programs.private.bin',)),
    'on12-cloth.private.command': (cloth, ('on12-cloth-programs.private.bin',)),
    'on12-geometry.private.command': (rock, ()),  # made in the game from its own meshes, no data file
    'on12-cards.private.command': (cards, ())}    # far trees, the same way (docs/REMASTER-FOLIAGE.md, section 7)
    for level, material, water, plants, roads, far, effects, units, cloth, rock, cards in (
        ('subtle', 7, 5, 3, 2, 1, 1, 1, 15, 1, 0), ('full', 63, 6, 2, 1, 2, 2, 2, 7, 2, 1))}
# Every pass but the fog over water (512). Full takes the coloured indirect light (1024)
# in place of the ambient occlusion (1) and the bounce light (4), and the finer contact
# shadows (2048) in place of the first ones (2), drifting cloud shadows (4096)
# and ground shadows of far trees (8192).
REMASTER_PASSES = {'full': 32248, 'subtle': 511}
REMASTER_LOOK = {'full': 0, 'subtle': 1}    # the host's default and subtle look
# Changes of detail without a visible switch (docs/REMASTER-LOD.md), only with an adapter that knows them
# (platform_standalone.SMOOTH_LOD_ADAPTERS): what the adapter reads from its environment, and the host's switches.
# Both levels take all of it: none of the parts needs a pass, a look or a data file that only Full has.
SMOOTH_LOD = dict.fromkeys(('full', 'subtle'), ({'S7_LOD_DISSOLVE': '1', 'S7_KEEP_PROPS': '1', 'S7_SHADOW_CASTERS': '1', 'S7_FINE_GROUND': '1', 'S7_ROCK_SHADING': '1'},
                       {'on12-dissolve.private.command': 1, 'on12-shadow.private.command': 1}))
FILL = 'on12-ui.private.command'
# Lab-qualified scene settings (ON12-FRAME-GENERATION.md, s7_play defaults).
GRADED, WATER_REACTIVE, PARTICLES = 0x80000000, 64, 128
CAMERA_MODE = 2519
MACHINE_MODE = CAMERA_MODE | 4096  # own motion of turning machines (docs/REMASTER-PARTICLES.md)
LEAF_MOTION = {'full': 512 | 1024}  # own motion of leaves in the wind (docs/ON12-REACTIVE-GRADING-TAA-COST.md)
FG_HUDLESS, FG_PACING, FG_QUEUE, FG_SWAP_LATENCY = 1, 1, 2, 1
# Host frame limiter (native/on12_frame_limiter.h): the frame rate is the divisor of
# the refresh rate nearest to LIMITER_FPS; a frame is released LIMITER_PHASE
# thousandths into a refresh period.
LIMITER_FPS, LIMITER_PHASE = 60, 100
FIXED_CAP, SAFETY_CAP = 60, 120
MODES = {'auto': 1, 'dlss': 4, 'fsr31': 2, 'fsr41': 3, 'fsr23': 6}  # worker wire backend; dlss: auto with a DLSS payload
COMMAND = struct.Struct('<4I')
CONNECTION = struct.Struct('<4I4Q4I8IfI')


def plain(path):
    value = Path(path).absolute()
    for part in (value, *value.parents):
        if part.is_symlink() or (hasattr(part, 'is_junction') and part.is_junction()):
            raise ValueError('on12_path_invalid')
    return value.resolve()


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


# ----------------------------------------------------------------- payload ---

def payload(root, *, qualified=None, directory=None):
    """Return {name: Path} for an admitted payload, else raise on12_unavailable."""
    directory = plain(Path(root) / DIRECTORY if directory is None else directory)
    manifest = directory / MANIFEST
    admitted = QUALIFIED_PAYLOADS if qualified is None else qualified
    if not manifest.is_file() or digest(manifest) not in admitted:
        raise ValueError('on12_unavailable')
    with manifest.open('rb') as stream:
        raw = stream.read(65537)
    value = json.loads(raw)
    if (len(raw) > 65536 or not isinstance(value, dict) or set(value) - {'frame_limiter', 'upscaler_choice', 'dlss'} != {'format', 'files'}
            or value.get('frame_limiter', True) is not True or value.get('upscaler_choice', True) is not True
            or value.get('dlss', True) is not True or 'dlss' in value and 'upscaler_choice' not in value
            or value['format'] != FORMAT or not isinstance(value['files'], dict)
            or set(value['files']) - set(BINARIES) - set(LICENSES) - set(DLSS if 'dlss' in value else ()) - {n for n in value['files'] if n.startswith(GENERATOR + '/')}
            or not {*BINARIES, *LICENSES, *(DLSS if 'dlss' in value else ())} <= set(value['files'])
            or value['files'].get(STUB) != STUB_SHA256 or value['files'].get(WRAPPER) != WRAPPER_SHA256):
        raise ValueError('on12_payload_invalid')
    result = {}
    for name, pin in value['files'].items():
        path = plain(directory / name)
        if not path.is_relative_to(directory) or not isinstance(pin, str) or len(pin) != 64 or digest(path) != pin:
            raise ValueError('on12_payload_changed')
        result[name] = path
    result['_pins'] = value['files']
    # Older hosts have no frame limiter: they keep dxwrapper's fixed 60 fps cap
    # and the v4 frame-generation command.
    result['_limiter'] = 'frame_limiter' in value
    # Older host and worker pairs know no FSR 2.3 and report no reasons.
    result['_upscalers'] = UPSCALERS if 'upscaler_choice' in value else tuple(u for u in UPSCALERS if u != 'fsr23')
    result['_dlss'] = 'dlss' in value
    return result


def package_available(package, *, qualified=None):
    """True when the release package carries a qualified On12 payload."""
    try:
        payload(package, qualified=qualified, directory=Path(package) / PACKAGE_DIRECTORY)
        return True
    except (OSError, ValueError, KeyError, TypeError):
        return False


def available(root, *, qualified=None):
    """Read-only UI state: (available, reason)."""
    try:
        payload(root, qualified=qualified)
        return True, None
    except (OSError, ValueError, KeyError, TypeError):
        return False, 'on12_unavailable'


def validate_settings(value):
    if value is None:
        return {**SETTINGS, 'remaster': REMASTER_DEFAULT}
    if (not isinstance(value, dict) or set(value) - {'upscaler', 'remaster', 'ultrawide'} != set(SETTINGS)
            or value['frame_generation'] not in FG_MODES or value['upscale'] not in UPSCALE
            or value.get('upscaler', 'auto') not in UPSCALERS or value.get('remaster', REMASTER_DEFAULT) not in ('off', *REMASTER)
            or type(value.get('ultrawide', False)) is not bool):
        raise ValueError('on12_settings_invalid')
    value = {**value, 'remaster': value.get('remaster', REMASTER_DEFAULT)}
    absent = dict(upscaler='auto', ultrawide=False)
    return {key: value[key] for key in (*SETTINGS, 'upscaler', 'remaster', 'ultrawide') if key in value and (key not in absent or value[key] != absent[key])}


def running_version(text):
    """('fsr31', {'fsr41': 0}) from the worker's "3.1.6 (4.1 not offered)"; a refused version has its SDK code."""
    if re.fullmatch(r'DLSS NGX [.\d]+', text or ''):
        return 'dlss', {}
    match = re.fullmatch(r'([234]\.\d)[.\d]*(?: \((.*)\))?', text or '')
    if match is None:
        return None, {}
    skipped = {f"fsr{m[1].replace('.', '')}": int(m[2] or 0) for m in re.finditer(r'([234]\.\d) (?:not offered|failed (\d+))', match[2] or '')}
    refused = re.search(r'\bDLSS (?:not offered|failed (\d+))', match[2] or '')
    if refused is not None:
        skipped = {'dlss': int(refused[1] or 0), **skipped}
    return 'fsr' + match[1].replace('.', ''), skipped


def render_size(output, upscale):
    """FSR render size for an output size (``native`` = FSR anti-aliasing only).

    The host needs the exact output aspect ratio, so the preset scale is
    rounded down to the next size with that ratio (2560x1440 quality: 1696x954)."""
    width, height = output
    numerator, denominator = UPSCALE[upscale]
    step = math.gcd(width, height)
    step_w, step_h = width // step, height // step
    count = (width * numerator // denominator) // step_w
    sw, sh = count * step_w, count * step_h
    if (not (640 <= sw <= width <= 4096 and 360 <= sh <= height <= 4096)
            or width > sw * 2 or height > sh * 2 or sw * height != sh * width):
        raise ValueError('on12_resolution_unsupported')
    return sw, sh


def dxwrapper_ini(limiter=False):
    """Release configuration: D3D9On12 on, no log file, a frame cap, no vsync emulation.

    dxwrapper's windowed vsync emulation waits in DwmFlush on every present and
    halved the On12 frame rate (docs/ON12-FRAME-GENERATION.md), so it stays off.
    The frame cap matches the DXVK pipeline (graphics_profile.CONFIG, 60): an
    uncapped client ran at 1000+ frames/s and, with several clients on one PC,
    starved a background client so far that a saved-game transfer stalled.
    With the host's own limiter only a higher safety cap remains, for the time
    before the host runs."""
    return ('[General]\nRealDllPath=AUTO\nWrapperMode=d3d9\nIncludeProcess=Settlers7R.exe\nDisableLogging=1\n'
            '[Plugins]\nLoadPlugins=0\n'
            '[Compatibility]\nEnableD3d9Wrapper=1\nD3d9to9Ex=0\nD3d9on12=1\n'
            '[d3d9]\nAnisotropicFiltering=0\nAntiAliasing=0\nLimitPerFrameFPS=%d\nForceVsyncMode=2\n'
            % (SAFETY_CAP if limiter else FIXED_CAP)).encode('ascii')


def dxwrapper_ini_pins():
    """Hashes of every configuration this launcher may have written."""
    return {hashlib.sha256(dxwrapper_ini(limiter)).hexdigest() for limiter in (False, True)}


# ----------------------------------------------------------- compatibility ---

def compatibility(files, *, timeout=30):
    """Run the x86 probe; {'ok': bool, 'code': int, 'stage': str}."""
    runtime = files[RUNTIME]
    try:
        result = subprocess.run([str(files[PROBE]), str(runtime.parent), files['_pins'][RUNTIME]],
                                capture_output=True, timeout=timeout, creationflags=0x08000000)
    except (OSError, subprocess.TimeoutExpired):
        return dict(ok=False, code=-1, stage='probe_start')
    code = result.returncode & 0xffffffff
    try:
        report = json.loads(result.stdout.decode('ascii', 'replace').strip().splitlines()[-1])
    except (ValueError, IndexError):
        report = {}
    if code == 0 and report.get('ok') is True:
        return dict(ok=True, code=0, stage='ok')
    stage = report.get('stage') if isinstance(report.get('stage'), str) else 'probe_crash'
    return dict(ok=False, code=code, stage=stage[:64])


# ------------------------------------------------------------ scene inputs ---

def _archive(root):
    for candidate in (Path(root) / 'Base/BBA/Gfx.bba', Path(root) / 'Data/Base/BBA/Gfx.bba'):
        if candidate.is_file():
            return plain(candidate)
    raise ValueError('on12_game_data_missing')


def scene_inputs(root, files, *, python=None, tick=None, remaster_data=False):
    """Return (motion, reactive) paths generated from this copy's own Gfx.bba.

    Cached per archive identity; a cached or new result must match the measured
    hashes, so a modified archive disables On12 instead of feeding the host
    unknown shader pairs. The missing remaster data is made beside it if remaster_data is set."""
    if remaster_data or not _motion_ready(root):
        make_data(root, files, python=python, tick=tick, remaster=remaster_data)
    if not _motion_ready(root):
        raise ValueError('on12_scene_inputs_failed')
    return tuple(plain(root) / CACHE / name for name in MOTION_FILES.values())


def _motion_key(root):
    archive = _archive(plain(root))
    stat = archive.stat()
    return dict(archive=str(archive), size=stat.st_size, mtime=stat.st_mtime_ns)


def _motion_ready(root):
    cache = plain(root) / CACHE
    try:
        return (json.loads((cache / MOTION_STATE).read_text(encoding='utf-8')).get('key') == _motion_key(root)
                and all(digest(cache / name) == SCENE_SHA256[kind] for kind, name in MOTION_FILES.items()))
    except (OSError, ValueError, AttributeError):
        return False


def _keep_motion(root, temporary):
    cache = plain(root) / CACHE
    for kind in MOTION_FILES:
        if digest(temporary / (kind + '.bin')) != SCENE_SHA256[kind]:
            raise ValueError('on12_scene_inputs_unknown')
    for kind, name in MOTION_FILES.items():
        os.replace(temporary / (kind + '.bin'), cache / name)
    _atomic(cache / MOTION_STATE, json.dumps(dict(key=_motion_key(root), **SCENE_SHA256)).encode('utf-8'))


def _remaster(root, files):
    """(archive, cache, table, keys, state) of the optional remaster data; an empty table for a payload without it."""
    root = plain(root)
    archive, cache = _archive(root), root / CACHE
    table = json.loads(files[REMASTER_TABLE].read_bytes()) if REMASTER_TABLE in files else {}
    stat, pins, keys = archive.stat(), files.get('_pins', {}), {}
    for name, part in table.items():
        if not part['own']:
            # Every generator module plus the part's own files: an update that changes one of them builds again.
            used = sorted({n for n in pins if n.startswith(GENERATOR + '/') and n.endswith('.py')} | {GENERATOR + '/' + n for n in part['sources']})
            keys[name] = hashlib.sha256(json.dumps([str(archive), stat.st_size, stat.st_mtime_ns, [(n, pins[n]) for n in used]]).encode()).hexdigest()
    try:
        state = json.loads((cache / REMASTER_STATE).read_bytes())
        state = {n: v for n, v in state.items() if v['key'] == (_motion_key(root) if n == MOTION else keys.get(n))}
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        state = {}
    return archive, cache, table, keys, state


def _remaster_built(cache, state, name):
    try:
        return 'sha256' in state.get(name, {}) and digest(cache / name) == state[name]['sha256']
    except OSError:
        return False


def data_state(root, files):
    """What is there and what is missing: {part: 'ready', 'missing' (to do) or the reason of a failure}, and the size on disk."""
    _, cache, _, keys, state = _remaster(root, files)
    ready = {MOTION: _motion_ready(root), **{name: _remaster_built(cache, state, name) for name in keys}}
    parts = {name: 'ready' if done else state.get(name, {}).get('failed', 'missing') for name, done in ready.items()}
    names = [*MOTION_FILES.values(), MOTION_STATE, REMASTER_STATE, *keys]
    return dict(parts=parts, bytes=sum((cache / name).stat().st_size for name in names if (cache / name).is_file()),
                todo=[name for name, done in ready.items() if not done and _worth_a_try(state, name)])


def _worth_a_try(state, name):
    """Without being asked: not again and again what cannot succeed. The player's own "make now" tries every part."""
    known = state.get(name, {})
    return not known.get('final') and known.get('tries', 0) < REMASTER_TRIES


def delete_data(root):
    """Remove all generated data; the next start or "make now" makes it again."""
    cache = plain(root) / CACHE
    with _data_lock(cache):
        for path in list(cache.iterdir()):
            if path.name.startswith(('remaster-', 'generate-')) and path.is_dir():
                shutil.rmtree(path, ignore_errors=True)
            elif path.is_file() and path.name not in (LAST_START, DATA_LOCK):
                path.unlink()


@contextlib.contextmanager
def _data_lock(cache, waiting=lambda: None):
    """One maker per game copy, across processes; Windows frees the lock with its owner, whatever ends it."""
    cache.mkdir(parents=True, exist_ok=True)
    with open(cache / DATA_LOCK, 'ab') as stream:
        while os.name == 'nt':
            import msvcrt
            try:
                stream.seek(0)
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
                break
            except OSError:
                waiting()
                time.sleep(TICK)
        yield


class _Maker:
    """One generator process in a job object: it and its helpers end with us, whatever ends us."""

    def __init__(self, command):
        import lan_child_job
        self.job, self.lines, self.over = lan_child_job.ServiceJob(), queue.SimpleQueue(), False
        self.used, self.quiet = 0, 0
        try:
            self.child = self.job.start(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                        creationflags=0x08000000 | 0x4000)  # no window, below normal priority
        except BaseException:
            self.job.close()
            raise
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        with self.child.stdout as stream:
            for line in stream:
                self.lines.put(line)
        self.lines.put(None)

    def results(self):
        while not self.lines.empty():
            line = self.lines.get()
            if line is None:
                self.over = True
                return
            try:
                value = json.loads(line)
            except ValueError:
                continue  # a line cut off by the end of the generator
            if isinstance(value, dict):
                yield value

    def stands_still(self, seconds):
        """No work of any process of the job for STANDSTILL. A sleeping PC counts as one tick; a slow one works."""
        used = _job_seconds(self.job)
        self.quiet += min(seconds, 5)
        if used is None or used - self.used > 1:
            self.used, self.quiet = used or 0, 0
        return self.quiet > STANDSTILL

    def close(self):
        self.job.close()
        self.child.wait()


def _job_seconds(job):
    if os.name != 'nt':
        return None
    data = (C.c_int64 * 6)()  # JOBOBJECT_BASIC_ACCOUNTING_INFORMATION: user and kernel time first
    if not C.WinDLL('kernel32').QueryInformationJobObject(W.HANDLE(job.handle), 1, data, C.sizeof(data), None):
        return None
    return (data[0] + data[1]) / 1e7


def make_data(root, files, *, python=None, tick=None, remaster=True, again=False):
    """Make the missing data from this copy's own archive (docs/REMASTER-PACKAGE.md).

    tick(dict(part, done, parts, share, elapsed, left)) is called several times a second. An exception
    from it (cancel) ends the generators at once and goes on to the caller. There is no time limit: only
    generators that do no work at all for STANDSTILL are ended. A finished part is stored, checked by its
    hash, the moment it is ready, so nothing of it is lost, whatever ends the rest. again: also parts
    that failed before. A failed part does not raise; LocalData/On12/remaster.json names the reason."""
    root = plain(root)
    cache = root / CACHE
    began, best, shown, weights = time.monotonic(), 0, None, {MOTION: MOTION_SECONDS}

    def tell(shares=None, left=None):
        nonlocal best, shown
        if tick is None:
            return
        shares = shares or {}
        going = [name for name in weights if 0 < shares.get(name, 0) < 1]
        # Parts made at the same time finish about in the order of the table: name one until it is done.
        shown = shown if shown in going and shown != MOTION else next(iter(going), None)
        whole = sum(weights.get(name, 1) for name in shares)
        best = max(best, sum(share * weights.get(name, 1) for name, share in shares.items()) / whole if whole else 0)
        tick(dict(part=shown, done=sum(share >= 1 for share in shares.values()), parts=len(shares), share=best,
                  elapsed=time.monotonic() - began, left=left))

    with _data_lock(cache, tell):
        makers, temporary = {}, cache / ('remaster-' + secrets.token_hex(4))
        archive, _, _, keys, state = _remaster(root, files)
        keys = keys if remaster else {}
        shares = {MOTION: float(_motion_ready(root)), **{name: float(_remaster_built(cache, state, name)) for name in keys}}
        wanted = [name for name in keys if shares[name] < 1 and (again or _worth_a_try(state, name))]
        reached, left, spoken = set(), None, time.monotonic()

        def failed(name, reason, final=False):
            state[name] = dict(key=keys.get(name) or _motion_key(root), failed=reason, final=final, tries=state.get(name, {}).get('tries', 0) + 1)

        def keep(name, result):
            """Store one part or its failure, and the state with it."""
            reached.add(name)
            if 'sha256' in result:
                try:
                    if digest(temporary / name) != result['sha256']:
                        raise ValueError
                    os.replace(temporary / name, cache / name)
                    shares[name], state[name] = 1.0, dict(key=keys[name], **result)
                except (OSError, ValueError) as error:
                    failed(name, 'result not stored: ' + type(error).__name__)
            else:
                reason = result.get('failed', 'unknown')
                # EOFError: a helper process of the generator went away without an answer. The next start may well succeed.
                failed(name, reason, result.get('final', False) and not reason.startswith('EOFError'))
            write_state()

        def write_state():
            try:
                _atomic(cache / REMASTER_STATE, json.dumps(state, indent=1).encode('utf-8'))
            except OSError:
                pass  # a full disk: the part is made again next time

        try:
            for old in (*cache.glob('remaster-*'), *cache.glob('generate-*')):  # left by an interrupted build
                shutil.rmtree(old, ignore_errors=True)
            generator = plain(files[RUNTIME].parent / GENERATOR)
            jobs = {}
            if shares[MOTION] < 1:
                jobs[MOTION] = ['generate.py', temporary / MOTION, FLAVOR]
            if wanted:
                jobs['remaster'] = ['tools/remaster/build_data.py', temporary, *wanted]
            for kind, (script, output, *more) in jobs.items():
                try:
                    output.mkdir(parents=True, exist_ok=True)
                    makers[kind] = _Maker([python or sys.executable, '-I', '-B', str(generator / script), str(archive), str(output), *more])
                except OSError as error:
                    for name in wanted if kind != MOTION else [MOTION]:
                        failed(name, 'generator did not start: ' + type(error).__name__)
                    write_state()
            while makers:
                now = time.monotonic()
                for kind, maker in list(makers.items()):
                    for value in maker.results():
                        if value.get('part') in wanted:
                            keep(value.pop('part'), value)
                        elif isinstance(value.get('progress'), dict):
                            weights = {**value['work'], MOTION: MOTION_SECONDS}
                            shares.update({name: min(share, .99) for name, share in value['progress'].items() if shares.get(name, 1) < 1})
                            left = value['left']
                    if kind == MOTION:
                        shares[MOTION] = 1 - math.exp(-(now - began) / MOTION_SECONDS)
                    still = maker.stands_still(now - spoken)
                    if not (maker.over or still):
                        continue
                    maker.close()
                    del makers[kind]
                    reason = f'no sign of life for {STANDSTILL} s' if still else f'generator ended with code {maker.child.returncode & 0xffffffff}'
                    if kind == MOTION:
                        try:
                            if maker.child.returncode:
                                raise ValueError(reason)
                            _keep_motion(root, temporary / MOTION)
                            state.pop(MOTION, None)
                        except (OSError, ValueError) as error:
                            failed(MOTION, type(error).__name__ if isinstance(error, OSError) else str(error))
                        shares[MOTION] = float(_motion_ready(root))
                    else:
                        for name in wanted:
                            if name not in reached:
                                failed(name, reason)
                                shares[name] = 0.0
                    write_state()
                spoken = now
                tell(shares, left if 'remaster' in makers else None)
                if makers:
                    time.sleep(TICK)
        finally:
            for maker in makers.values():
                maker.close()
            shutil.rmtree(temporary, ignore_errors=True)


def wants_remaster(settings):
    """True when these saved On12 settings need the remaster data: with a level, not for the interface fill."""
    return validate_settings(settings)['remaster'] != 'off'


def remaster_available(package):
    """True when the package's On12 payload, already checked by package_available, carries the remaster."""
    return (Path(package) / PACKAGE_DIRECTORY / REMASTER_TABLE).is_file()


def remaster_missing(root, files):
    """{part: reason} of the parts that could not be built."""
    try:
        _, cache, table, _, state = _remaster(root, files)
        return {name: state.get(name, {}).get('failed', 'not built') for name, part in table.items()
                if not part['own'] and not _remaster_built(cache, state, name)}
    except (OSError, ValueError, KeyError, TypeError):
        return {'all': 'data not readable'}


def remaster_files(root, files):
    """{name beside the host: source} of the parts that are present and checked."""
    try:
        _, cache, table, _, state = _remaster(root, files)
        found = {name: files.get(REMASTER_OWN + name) if part['own'] else cache / name if _remaster_built(cache, state, name) else None
                 for name, part in table.items()}
        return {table[name]['target']: path for name, path in found.items() if path is not None}
    except (OSError, ValueError, KeyError, TypeError):
        return {}


# ------------------------------------------------------------- packets ---

def host_configuration(report, render, output):
    """WePlayOn12SceneInitialize v3 (scene-only reconstruction)."""
    raw = str(report).encode('utf-16le')
    sw, sh = render
    ow, oh = output
    if (Path(report).name != 'on12-spatial-live.private.json' or len(raw) > 1022
            or not (640 <= sw <= ow <= 4096 and 360 <= sh <= oh <= 4096 and ow <= sw * 2 and oh <= sh * 2 and sw * oh == sh * ow)):
        raise ValueError('on12_host_configuration_invalid')
    return struct.pack('<7I', 1052, 3, 3, sw, sh, ow, oh) + raw.ljust(1024, b'\0')


def scene_extent(state):
    """((render width, height), (output width, height)) of a live report, None when no worker accepts them."""
    sizes = tuple(state.get(key) for key in ('scene_width', 'scene_height', 'output_width', 'output_height'))
    if any(type(value) is not int for value in sizes):
        return None
    sw, sh, ow, oh = sizes
    if not (0 < sw <= ow <= 4096 and 0 < sh <= oh <= 4096 and sw * oh == sh * ow):
        return None
    return (sw, sh), (ow, oh)


def value_command(sequence, value):
    return struct.pack('<4I', 16, 1, sequence, value)


def remaster_command(sequence, passes, look):
    return struct.pack('<6I', 24, 1, sequence, passes, 0, look)


def frame_generation_command(sequence, mode, limiter=False):
    if limiter:
        return struct.pack('<12I', 48, 5, sequence, FG_MODES[mode], FG_HUDLESS, FG_PACING, 0, FG_QUEUE, FG_SWAP_LATENCY,
                           1, LIMITER_FPS, LIMITER_PHASE)
    return struct.pack('<9I', 36, 4, sequence, FG_MODES[mode], FG_HUDLESS, FG_PACING, 0, FG_QUEUE, FG_SWAP_LATENCY)


def scene_command(sequence, motion_sha256, roles_sha256):
    """Continuous TAA/reconstruction inputs (on12_auto_motion v5)."""
    return struct.pack('<4I32s32s2I', 88, 5, sequence, 0, bytes.fromhex(motion_sha256), bytes.fromhex(roles_sha256), 7, 0)


def connection_command(source, peer, handles, nonce, render, output, sequence, generation, mode='auto'):
    """on12-reconstruction command v2 (same wire format as the lab session)."""
    sw, sh = render
    ow, oh = output
    packet = CONNECTION.pack(CONNECTION.size, 1, source['pid'], peer['pid'], source['creation'], peer['creation'], *handles,
                             *(int(nonce[n:n + 8], 16) for n in range(0, 32, 8)), sw, sh, ow, oh, 0, 3, MODES[mode], 0, .01, 0)
    return COMMAND.pack(COMMAND.size + len(packet) + 8, 2, sequence, 1) + packet + struct.pack('<Q', generation)


def _atomic(path, data):
    temporary = path.with_name(path.name + '.' + secrets.token_hex(4) + '.tmp')
    try:
        temporary.write_bytes(data)
        os.replace(temporary, path)
    except OSError:
        try:
            temporary.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def gold_screen_size(options, size):
    """Gold reads its window size only from Options.ini ([Quality] ScreenWidth/
    ScreenHeight) and ignores -width/-height; the scene host needs the exact size."""
    width, height = size
    raw = options.read_bytes().decode('utf-8', 'replace') if options.exists() else ''
    newline = '\r\n' if '\r\n' in raw else '\n'
    lines = raw.splitlines() or ['[Quality]']
    if not any(line.strip().lower() == '[quality]' for line in lines):
        lines = ['[Quality]', *lines]
    values = {'screenwidth': f'ScreenWidth = {width}', 'screenheight': f'ScreenHeight = {height}', 'fullscreen': 'FullScreen = 0'}
    result, section, written = [], None, set()
    for line in lines:
        stripped = line.strip()
        if stripped.startswith('[') and stripped.endswith(']'):
            if section == '[quality]':
                result.extend(value for key, value in values.items() if key not in written)
                written.update(values)
            section = stripped.lower()
            result.append(line)
            continue
        key = stripped.split('=', 1)[0].strip().lower()
        if section == '[quality]' and key in values:
            if key not in written:
                result.append(values[key])
                written.add(key)
            continue
        result.append(line)
    if section == '[quality]':
        result.extend(value for key, value in values.items() if key not in written)
    data = (newline.join(result) + newline).encode('utf-8')
    options.parent.mkdir(parents=True, exist_ok=True)
    _atomic(options, data)


# ------------------------------------------------------- renderer staging ---

def apply_renderer(root, executable, files):
    """Stage dxwrapper + D3D9On12 beside the game; DXVK's d3d9.dll is restored after."""
    root, executable = plain(root), plain(executable)
    journal = root / JOURNAL
    if journal.exists():
        recover_renderer(root, executable, files)
    bin_directory = executable.parent
    current = bin_directory / 'd3d9.dll'
    if not current.is_file() or digest(current) != DXVK_SHA256:
        raise ValueError('renderer_payload_invalid')
    for name in ('dxwrapper.dll', 'd3d9on12.dll', 'dxwrapper.ini'):
        if (bin_directory / name).exists():
            raise ValueError('renderer_payload_invalid')
    backup = root / CACHE / 'dxvk-d3d9.dll'
    backup.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(current, backup)
    if digest(backup) != DXVK_SHA256:
        raise ValueError('renderer_payload_invalid')
    _atomic(journal, json.dumps({'renderer': 'on12'}).encode())
    try:
        for target, source in DEPLOYED.items():
            raw = dxwrapper_ini(files.get('_limiter', False)) if source is None else files[source].read_bytes()
            if source is not None and hashlib.sha256(raw).hexdigest() != files['_pins'][source]:
                raise ValueError('on12_payload_changed')
            _atomic(bin_directory / target, raw)
    except BaseException:
        recover_renderer(root, executable, files)
        raise


def recover_renderer(root, executable, files=None, package=None):
    """Undo an On12 start that did not finish its own cleanup (launcher crash).

    Every launch path calls this first; it only acts on an existing journal and
    never while any game is running. When the saved DXVK file is gone or damaged (antivirus, power loss), the same
    file comes from the launcher package."""
    root, executable = plain(root), plain(executable)
    journal = root / JOURNAL
    if not journal.exists():
        return
    import graphics_profile
    graphics_profile.ensure_closed()
    bin_directory = executable.parent
    backup = root / CACHE / 'dxvk-d3d9.dll'
    if backup.is_file() and digest(backup) == DXVK_SHA256:
        original = backup.read_bytes()
    elif package is not None:
        original = graphics_profile._canonical_launch_payload(package)
    else:
        raise ValueError('renderer_payload_invalid')
    allowed = {'d3d9.dll': {STUB_SHA256, DXVK_SHA256}, 'dxwrapper.dll': {WRAPPER_SHA256}, 'd3d9on12.dll': None,
               'dxwrapper.ini': dxwrapper_ini_pins()}
    if files is not None:
        allowed['d3d9on12.dll'] = {files['_pins'][RUNTIME]}
    for name, pins in allowed.items():
        path = bin_directory / name
        if path.exists() and pins is not None and digest(path) not in pins:
            raise ValueError('renderer_payload_invalid')
    for name in ('dxwrapper.dll', 'd3d9on12.dll', 'dxwrapper.ini'):
        (bin_directory / name).unlink(missing_ok=True)
    _atomic(bin_directory / 'd3d9.dll', original)
    shutil.rmtree(root / SESSION, ignore_errors=True)
    journal.unlink()


# ------------------------------------------------------------------ session ---

def _kernel():
    k = C.WinDLL('kernel32', use_last_error=True)
    for name, args, result in (
            ('GetCurrentProcess', [], W.HANDLE), ('CloseHandle', [W.HANDLE], W.BOOL),
            ('DuplicateHandle', [W.HANDLE, W.HANDLE, W.HANDLE, C.POINTER(W.HANDLE), W.DWORD, W.BOOL, W.DWORD], W.BOOL),
            ('SetProcessAffinityMask', [W.HANDLE, C.c_size_t], W.BOOL),
            ('GetProcessAffinityMask', [W.HANDLE, C.POINTER(C.c_size_t), C.POINTER(C.c_size_t)], W.BOOL),
            ('GetPriorityClass', [W.HANDLE], W.DWORD), ('SetPriorityClass', [W.HANDLE, W.DWORD], W.BOOL),
            ('GetProcessTimes', [W.HANDLE, C.POINTER(W.FILETIME), C.POINTER(W.FILETIME), C.POINTER(W.FILETIME),
                                 C.POINTER(W.FILETIME)], W.BOOL)):
        function = getattr(k, name)
        function.argtypes, function.restype = args, result
    return k


def _identity(handle, pid):
    k = _kernel()
    created, exited, system, user = W.FILETIME(), W.FILETIME(), W.FILETIME(), W.FILETIME()
    if not k.GetProcessTimes(int(handle), C.byref(created), C.byref(exited), C.byref(system), C.byref(user)):
        raise C.WinError(C.get_last_error())
    return dict(pid=pid, creation=(created.dwHighDateTime << 32) | created.dwLowDateTime)


class Session:
    """One On12 game start. All methods are called by the launcher thread that owns the game."""

    def __init__(self, root, executable, files, settings, output_size, scene, note=None, *, remaster_data=None):
        # remaster_data: copy the remaster data beside the host. Default: when a level is saved. A lab session
        # sets it to switch effects on in the running game although it starts as Off.
        self.note = note  # note(code) goes to the launcher's history
        self.noted = set()
        self.camera = (1, CAMERA_MODE)  # last command: sequence, mode
        self.root, self.executable, self.files = plain(root), plain(executable), files
        self.settings = validate_settings(settings)
        self.remaster_data = wants_remaster(settings) if remaster_data is None else remaster_data
        self.output = tuple(output_size)
        self.render = render_size(self.output, self.settings['upscale'])
        self.scene = scene
        self.directory = self.root / SESSION
        self.report = self.directory / 'on12-spatial-live.private.json'
        self.host_started = self.armed = self.failed = False
        self.worker = self.remote = None
        self.sequence = 0
        self.generation = 0
        self.attempted = set()
        self.pending = (0, 0.0)  # newest device generation and when it was first seen
        self.wanted = True
        self.reason = None
        self.level = None  # remaster level of this start
        self.play = dict(mark=None, rates={}, last={}, written=time.monotonic())
        self.smooth_lod = False  # set by the launcher before prepare(): this copy's adapter knows SMOOTH_LOD
        self.thread = None
        self.stopping = False

    # Before the game starts: fresh control directory, settings for the host's first frame.
    def prepare(self):
        if self.directory.exists():
            shutil.rmtree(self.directory)
        self.directory.mkdir(parents=True)
        if len(str(self.report)) < 40:
            raise ValueError('on12_path_invalid')
        _atomic(self.directory / 'on12-reactive-grade.private.command',
                value_command(1, GRADED | WATER_REACTIVE | (PARTICLES << 8)))
        if self.files.get('_limiter', False) or self.settings['frame_generation'] != 'off':
            _atomic(self.directory / 'on12-frame-generation.private.command',
                    frame_generation_command(1, self.settings['frame_generation'], self.files.get('_limiter', False)))
        motion, reactive = self.scene
        shutil.copyfile(motion, self.directory / 'on12-motion-native-assets.private.bin')
        shutil.copyfile(reactive, self.directory / 'on12-reactive-sources.private.bin')
        # Optional remaster data (docs/REMASTER-PACKAGE.md). Without it the host's switches do nothing.
        found = remaster_files(self.root, self.files) if self.remaster_data else {}
        unusable = {}
        for target, source in list(found.items()):
            try:
                shutil.copyfile(source, self.directory / target)
            except OSError as error:  # a full disk: the game starts without this part
                (self.directory / target).unlink(missing_ok=True)
                del found[target]
                unusable[target] = 'not copied: ' + type(error).__name__
        # A payload without the remaster has a host without its switches.
        level = self.level = self.settings['remaster'] if REMASTER_TABLE in self.files and self.settings['remaster'] != 'off' else None
        self.camera = (1, CAMERA_MODE | LEAF_MOTION.get(level, 0))
        _atomic(self.directory / 'on12-camera-motion.private.command', value_command(*self.camera))
        if level or (REMASTER_TABLE in self.files and self.settings.get('ultrawide')):
            _atomic(self.directory / FILL, value_command(1, 1))
        if level:
            for name, (value, needed) in REMASTER[level].items():
                if set(needed) <= set(found):  # otherwise the game's own picture stays
                    _atomic(self.directory / name, value_command(1, value))
            _atomic(self.directory / 'on12-remaster.private.command', remaster_command(1, REMASTER_PASSES[level], REMASTER_LOOK[level]))
            for name, value in self._smooth_lod()[1].items():
                _atomic(self.directory / name, value_command(1, value))
            missing = {**remaster_missing(self.root, self.files), **unusable}
            self._keep(remaster=dict(level=level, missing=missing))
            if missing:
                self._tell('on12_remaster_incomplete')

    def _smooth_lod(self):
        return SMOOTH_LOD.get(self.level, ({}, {})) if self.smooth_lod else ({}, {})

    def adapter_environment(self):
        """Environment of the game for this start, after prepare(): the level decides, not the caller."""
        return dict(self._smooth_lod()[0])

    def _invoke(self, owned, name, config, export):
        import native_graphics_loader as loader
        return loader._invoke(owned, self.files[name], self.files['_pins'][name], config, export,
                              renderer_sha256=STUB_SHA256)

    def on_initialized(self, owned):
        """Owned-child startup hook: the scene host hooks the engine's device getter.

        A failure here ends this start with on12_start_failed; the launcher's
        graphics startup guard then restores the last working settings."""
        try:
            self._invoke(owned, HOST, host_configuration(self.report, self.render, self.output),
                         b'WePlayOn12SceneInitialize\0')
        except (OSError, RuntimeError, ValueError) as error:
            raise ValueError('on12_start_failed') from error
        self.host_started = True

    def chain(self, previous):
        """Run the launcher's own startup hook (e.g. crossplay) before On12's."""
        def initialized(owned):
            if previous is not None:
                previous(owned)
            self.on_initialized(owned)
        return initialized

    def start(self, game):
        """Observe the running game from a daemon thread until it exits."""
        import threading

        def run():
            while game.poll() is None and not self.stopping:
                self.observe(game)
                time.sleep(0.1)
        self.thread = threading.Thread(target=run, name='on12-session', daemon=True)
        self.thread.start()

    def _live(self, path):
        try:
            return json.loads(path.read_bytes())
        except (OSError, ValueError):
            return None

    def observe(self, owned):
        """Poll from the launcher's wait loop. Failures stop On12 features, never the game."""
        if self.failed:
            return
        try:
            state = self._live(self.report)
            if not state or state.get('format') != 's7-on12-spatial-live-v1':
                return
            if not self.armed:
                ready = (state.get('initialized') is True and state.get('stopped') is False and state.get('scene_only') is True
                         and state.get('failure') == 0 and state.get('scene_extent_ready') is True
                         # The interface is enough: waiting for a world showed its first half second without the remaster.
                         and any(type(state.get(key)) is int and state[key] > 0 for key in ('ui_draw_calls', 'composite_draw_calls'))
                         and all(state.get(key) is True for key in ('automatic_supported', 'reactive_supported',
                                                                     'taa_supported', 'continuous_taa_supported'))
                         and state.get('projection_jitter_hr') == 0 and state.get('native_jitter_remaining', 0) == 0
                         and state.get('reconstruction_ready') is True)
                if ready:
                    try:
                        _atomic(self.directory / 'on12-auto-motion.private.command',
                                scene_command(1, SCENE_SHA256['motion'], SCENE_SHA256['reactive']))
                    except OSError:  # held for a moment by a virus scanner: next poll
                        return
                    self.armed = True
            self._reconstruction(owned, state)
            self._machines(state)
            self._report(state)
            self._play(state)
        except Exception as error:  # noqa: BLE001 - On12 features stop, the game never does
            self.failed = True
            # No text of a system error: it can hold a path.
            self.reason = type(error).__name__ + ('' if isinstance(error, OSError) else ': ' + str(error)[:96])

    # Numbers of the running game for the support package. Without them a player's picture fault or slow PC looks
    # healthy there: the live report ends with the game, and last-start.json knew only the start.
    PLAY_LAST = ('failure', 'errors', 'resets', 'last_hr', 'output_width', 'output_height', 'scene_width', 'scene_height',
                 'reconstruction_ready', 'reconstruction_applied', 'reconstruction_fallbacks', 'reconstruction_failed', 'remaster_enabled',
                 'remaster_result', 'automatic_ordered_frames', 'automatic_unpublished_frames', 'automatic_rejected', 'automatic_failures',
                 'temporal_reject_reason', 'automatic_missing_vertex', 'automatic_missing_pixel', 'scene_light_rejects', 'sun_mask_rejects',
                 'material_failed', 'water_failed', 'foliage_failed', 'effects_failed', 'roads_failed', 'units_failed', 'cloth_failed',
                 'farground_failed', 'geometry_failed', 'cards_failed', 'fg_state', 'fg_failures', 'fg_timeouts',
                 'limiter_cap', 'limiter_refresh_hz', 'limiter_generate', 'limiter_frames', 'limiter_late',
                 'limiter_fps', 'remaster_wanted', 'remaster_relief', 'remaster_relief_changes', 'remaster_fps',
                 'geometry_start_frames', 'jitter_suspended_frames')

    def _play(self, state, *, write=False):
        """Frame rate of the world, once a second, and the counters of refused or failed work."""
        now, frames = time.monotonic(), state.get('automatic_ordered_frames') if state else None
        play = self.play
        if type(frames) is int:
            play['last'] = {key: state[key] for key in self.PLAY_LAST if type(state.get(key)) in (int, float, bool, str)}
            rejects = state.get('temporal_rejects')
            if isinstance(rejects, dict):
                play['last']['rejects'] = {key: n for key, n in rejects.items() if type(n) is int}
            before, at = play['mark'] or (frames, now)
            if play['mark'] is None or now - at >= 1:
                # A menu, a loading screen or a minimized game draws no world: such a second says nothing.
                if frames > before and now - at < 2:
                    rate = min(int((frames - before) / (now - at) + .5), 400)
                    play['rates'][rate] = play['rates'].get(rate, 0) + 1
                play['mark'] = (frames, now)
        if not play['rates'] and not self.reason or not (write or now - play['written'] >= 60):
            return
        play['written'], seconds, left = now, sum(play['rates'].values()), {}
        for name, share in (('slowest_5_percent', .05), ('median', .5)):
            count = 0
            for rate in sorted(play['rates']):
                count += play['rates'][rate]
                if count >= seconds * share:
                    left[name] = rate
                    break
        self._keep(play=dict(world_seconds=seconds, real_fps=left, seconds_below_40=sum(n for r, n in play['rates'].items() if r < 40),
                             stopped=self.reason, worker_exit=self.worker.poll() if self.worker else None, last=play['last']))

    def _reconstruction(self, owned, state):
        generation = state.get('reconstruction_device_generation')
        ready = (state.get('initialized') is True and state.get('scene_only') is True and state.get('stopped') is False
                 and state.get('failure') == 0 and state.get('reconstruction_reconnect_supported') is True
                 and state.get('reconstruction_device_ready') is True and type(generation) is int and generation >= 1)
        if self.worker is None:
            if ready:
                self._start(owned, state)
            return
        observed = state.get('reconstruction_sequence')
        if self.remote and type(observed) is int and observed >= self.sequence and state.get('reconstruction_config_complete') is True:
            if observed != self.sequence:
                raise RuntimeError('on12_worker_handshake')
            if state.get('reconstruction_pipes_consumed') is False:
                self._close_remote(owned)
            self.remote = None
            if state.get('reconstruction_accepted_sequence', 0) >= self.sequence:
                self.wanted = state.get('reconstruction_desired') is True
        if (ready and self.wanted and self.remote is None and generation > self.generation
                and state.get('reconstruction_ready') is False and self.worker.poll() is not None):
            self._start(owned, state)

    def _machines(self, state):
        """With the remaster, turning machines get motion of their own while frame generation really runs."""
        if not self.level:
            return
        running = state.get('fg_state') == 2 and state.get('limiter_generate') is True
        sequence, mode = self.camera
        wanted = (MACHINE_MODE if running else CAMERA_MODE) | LEAF_MOTION.get(self.level, 0)
        if wanted != mode:
            try:
                _atomic(self.directory / 'on12-camera-motion.private.command', value_command(sequence + 1, wanted))
            except OSError:  # the host reads the old command: next poll
                return
            self.camera = (sequence + 1, wanted)

    def _report(self, state):
        """Name the FSR version and frame generation in use, and why a better one is not.

        The history gets codes; LocalData/On12/last-start.json keeps the worker's own report for the support package."""
        if self.worker is None:
            return
        run = self.directory / f'worker-{self.sequence:04d}'
        backend = self._live(run / 'worker-backend.private.json')
        provider = state.get('reconstruction_provider') if state.get('reconstruction_ready') is True else None
        if self._once('upscaler', bool(provider)):
            version, skipped = running_version(provider)
            self._tell(f'on12_uses_{version}' if version else None)
            nvidia = ((backend or {}).get('device') or {}).get('vendor_id') == 0x10de
            for name, code in skipped.items():
                if name == 'dlss' and not code and not nvidia:  # other cards never have it: nothing to tell
                    continue
                self._tell(f"on12_{'refused' if code else 'missing'}_{name}")
            chosen = self.settings.get('upscaler', 'auto')
            if chosen != 'auto' and chosen not in (version, *skipped):  # an older payload without this choice
                self._tell('on12_missing_' + chosen)
            self._keep(backend=backend, provider=provider, upscaler=chosen)
        elif backend is None and self.worker.poll() is None:
            return
        elif backend is not None and backend.get('result') and self._once('upscaler', True):
            self._tell('on12_uses_none')
            self._keep(backend=backend, provider=None, upscaler=self.settings.get('upscaler', 'auto'))
        files = sorted(run.glob('worker-presentation-*.private.json'))
        presentation = self._live(files[-1]) if files else None
        if presentation is not None and self._once('frame_generation', True):
            name = str(presentation.get('provider', ''))
            code = 'none' if presentation.get('result') else 'dlss' if name.startswith('DLSS') else 'ml' if name.startswith('4.') else '31'
            self._tell('on12_frame_generation_' + code)
            self._keep(frame_generation=presentation)

    def _once(self, key, now):
        if not now or key in self.noted:
            return False
        self.noted.add(key)
        return True

    def _tell(self, code):
        if code and self.note is not None:
            self.note(code)

    def _keep(self, **values):
        path = self.root / CACHE / LAST_START
        self.kept = {**getattr(self, 'kept', dict(format='s7-on12-last-start-v1')), **values}
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            _atomic(path, json.dumps(self.kept, indent=1).encode('utf-8'))
        except OSError:  # only for the support package: neither the start nor the supervision depends on it
            pass

    def _start(self, owned, state):
        import msvcrt
        generation = state['reconstruction_device_generation']
        if generation in self.attempted:
            return
        # The host scales its scene to the window's present size after every device reset; the worker follows it.
        extent = scene_extent(state)
        if extent is None or not self._settled(generation):
            return
        self.render, self.output = extent
        self.attempted.add(generation)
        self.sequence = max(self.sequence, state.get('reconstruction_sequence', 0)) + 1
        self.generation = generation
        k = _kernel()
        game_mask, system = C.c_size_t(), C.c_size_t()
        if not k.GetProcessAffinityMask(int(owned._handle), C.byref(game_mask), C.byref(system)) or not game_mask.value:
            raise C.WinError(C.get_last_error())
        priority = k.GetPriorityClass(int(owned._handle))
        run = self.directory / f'worker-{self.sequence:04d}'
        run.mkdir()
        nonce = secrets.token_hex(16)
        fds = []
        try:
            ar, aw = os.pipe(); fds += [ar, aw]
            br, bw = os.pipe(); fds += [br, bw]
            self.worker = subprocess.Popen([str(self.files[WORKER]), '--worker', nonce], cwd=run, stdin=ar, stdout=bw,
                                           stderr=subprocess.DEVNULL, close_fds=True, creationflags=0x08000000)
            # With frame generation the worker paces the display: keep it off the game's CPUs.
            mask = system.value & ~game_mask.value if self.settings['frame_generation'] != 'off' else 0
            mask = mask or game_mask.value
            k.SetProcessAffinityMask(int(self.worker._handle), mask)
            if priority:
                k.SetPriorityClass(int(self.worker._handle), priority)
            remote = []
            for fd in (br, aw):
                handle = W.HANDLE()
                if not k.DuplicateHandle(k.GetCurrentProcess(), msvcrt.get_osfhandle(fd), int(owned._handle),
                                         C.byref(handle), 0, False, 2):
                    raise C.WinError(C.get_last_error())
                remote.append(int(handle.value))
            self.remote = remote
            source = _identity(owned._handle, owned.pid)
            peer = _identity(self.worker._handle, self.worker.pid)
            _atomic(self.directory / 'on12-reconstruction.private.command',
                    connection_command(source, peer, tuple(remote), nonce, self.render, self.output, self.sequence, generation, self._mode()))
        finally:
            for fd in fds:
                os.close(fd)

    def _settled(self, generation):
        """Pulling at the window's edge resets the device many times a second: only the last size gets a worker."""
        now = time.monotonic()
        if self.pending[0] != generation:
            self.pending = (generation, now)
        return not self.attempted or now - self.pending[1] >= SETTLE_SECONDS

    def _mode(self):
        chosen = self.settings.get('upscaler', 'auto')
        offered = self.files.get('_upscalers', ('auto',))
        chosen = chosen if chosen in offered else 'auto'
        return 'dlss' if chosen == 'auto' and self.files.get('_dlss') else chosen

    def _close_remote(self, owned):
        k = _kernel()
        for raw in self.remote or ():
            local = W.HANDLE()
            if k.DuplicateHandle(int(owned._handle), raw, k.GetCurrentProcess(), C.byref(local), 0, False, 3):
                k.CloseHandle(local)
        self.remote = None

    def close(self):
        """After the game exited: the worker ends with its pipes; remove the control files."""
        self.stopping = True
        if self.thread is not None:
            self.thread.join(timeout=5)
        self._play(None, write=True)
        try:
            if self.worker is not None and self.worker.poll() is None:
                try:
                    self.worker.wait(timeout=12)
                except subprocess.TimeoutExpired:
                    self.worker.terminate()
                    self.worker.wait(timeout=10)
        finally:
            shutil.rmtree(self.directory, ignore_errors=True)
