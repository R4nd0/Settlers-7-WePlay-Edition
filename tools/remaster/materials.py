r"""Material programs of the remaster, built on the player's PC (docs/REMASTER-MATERIALS.md).

    python tools/remaster/materials.py build --archive <Gfx.bba> --output work/materials/build-01
    python tools/remaster/materials.py texture --output work/materials/texture-01

`build` reads the shader source in the player's own archive, puts
native/remaster_material.hlsl between its helpers and its pixel programs, and
compiles the named programs with the Windows compiler. The result, materials.bin,
names every original vertex/pixel pair by SHA-256. Nothing in it may be
committed or shipped: it contains the game's programs. The archive stays unchanged.
"""
import argparse
import ctypes
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
SOURCE, PROPS = ROOT / 'native/remaster_material.hlsl', ROOT / 'native/remaster_material_props.hlsl'
MAGIC = b'S7MATRL1'
HEADER, PAIR, PROGRAM = struct.Struct('<8s4I32s'), struct.Struct('<32s32s2I'), struct.Struct('<2I32s')
FLAVORS = dict(ATI='ATI', NV='NVIDIA', ATIx='ATIx')
ROCK, STONE, GROUND = 1, 2, 4  # switch groups

# The relief moves every texture coordinate that lies on the surface, never the ones on the screen or the shadow map.
RELIEF = ('[branch] if (g_RemasterRelief.w > 0) {{ RemasterFrame f = RemasterStart(i.m_Normal.xyz, i.m_View.xyz, g_PSSunDirection.xyz, i.{coord}.xy, g_RemasterRelief.{range}, g_RemasterSteps.{gain}, {reach}); '
          'float2 way = RemasterRelief(g_NormalMap, i.{coord}.xy, {own}, i.m_Tangent.xyz, i.m_Binormal.xyz, f, {moved}); {move} }}\n    ')
def relief(range, coord, own, *moves):
    # The derivatives of the coordinates are taken before the branch.
    return ''.join(f'float4 dx{n} = float4(ddx({c}){fill}), dy{n} = float4(ddy({c}){fill}); ' for n, (c, fill) in enumerate(moves)) + RELIEF.format(
        range=range, gain=dict(x='z', y='w')[range], reach=dict(x='.015', y='.011')[range], coord=coord, own=own, moved=0 if range == 'x' or not moves else .6, move=' '.join(f'{c} += (dx{n} * way.x + dy{n} * way.y).{dict([("", "xyzw"), (", 0", "xyz"), (", 0, 0", "xy")])[fill]};' for n, (c, fill) in enumerate(moves)))


# Without a view direction there is no relief: the far levels of the cliffs, mountains, surfaces without a highlight.
ON_ROCK = relief('x', 'm_TexCoord0', 9, ('i.m_TexCoord0', ''), ('i.m_TexCoord1', ', 0'))
ON_ROCK_1 = relief('x', 'm_TexCoord0', 9, ('i.m_TexCoord0', ''))
ON_SEDIMENT = relief('x', 'm_TexCoord0', 0, ('i.m_TexCoord0', ''), ('i.m_TexCoord1', ', 0'))
# Buildings share one texture: a long way would show the neighbour's colours.
ON_STONE = relief('y', 'm_TexCoord', 0, ('i.m_TexCoord', ', 0, 0'))
ON_WALL = relief('y', 'm_TexCoord', 0, ('i.m_TexCoord', ', 0, 0'), ('i.m_TexCoord2.xy', ', 0, 0'))
ON_CUT = relief('y', 'm_TexCoord', 0)  # cut-out textures: the shadow only, their outline stays
UV = 'RemasterRockUV(i.m_TexCoord0.xy * {}, i.m_Tangent.xyz, i.m_Binormal.xyz);'
# Paving has a normal map, which the game drops beyond 32 m; it stays as far as the relief goes.
# View and sun come in the frame of the ground.
ON_PAVING = ('[branch] if (g_RemasterRelief.w > 0) { RemasterFrame f = RemasterStartGround(i.m_TSView.xyz, normalize(i.m_TSLight.xyz), i.m_TexCoord0.zw, g_RemasterRelief.z); '
             'float2 dx = ddx(i.m_TexCoord0.zw), dy = ddy(i.m_TexCoord0.zw); [branch] if (GetAlpha(i.m_TexCoord1.xy) > .02f) { '
             'float2 way = RemasterRelief(g_DetailNormalMap, i.m_TexCoord0.zw, 0, float3(1, 0, 0), float3(0, 1, 0), f, 1); i.m_TexCoord0.zw += dx * way.x + dy * way.y; '
             'i.m_Weight.y = max(i.m_Weight.y, f.fade * .6f); } }\n    ')
CRAFT = 'RemasterCraft(i.m_TexCoord.xy, i.m_View.xyz, i.m_Normal.xyz, 1);\n    '  # carts and ships only
# Own drawn surfaces: the derivatives before the relief moves the coordinates.
FLAT = 'float4 wide = float4(ddx(i.m_TexCoord.xy), ddy(i.m_TexCoord.xy));\n    '
DRAWN = 'RemasterSurfaces(i.m_TexCoord.xy, wide, 1);\n    '
PLAYER = 'SurfacePlayer(i.m_PlayerColor.rgb);\n    '  # what the game mixes into the picture belongs to its forms
# Fortifications mix two places of one picture: the drawing follows the stronger one.
FLAT_WALL = FLAT + 'float4 wide2 = float4(ddx(i.m_TexCoord2.xy), ddy(i.m_TexCoord2.xy));\n    '
DRAWN_WALL = ('float second = i.m_TexCoord2.z > .5f; RemasterSurfaces(lerp(i.m_TexCoord.xy, i.m_TexCoord2.xy, second), lerp(wide, wide2, second), '
              'abs(i.m_TexCoord2.z * 2 - 1));\n    ')
LAYER = 'RemasterGround(i.m_TexCoord0, i.m_TexCoord1.zw, i.m_TexCoord1.xy, {}, i.m_ShadowCoord.w);'
SIDES = 'i.m_Weight = RemasterSides(i.m_Weight, i.m_TexCoord1); '
WORLD = 'RemasterRockWorld(i.m_TexCoord1 * {}, i.m_Weight);'
# Snow as the game lays it on: by the steepness of the surface and the map's season.
SNOW = ('float4 cover = tex2D(g_CoverMap, i.m_TexCoord0.zw); float up = max(GetWorldSpaceNormal(i.m_TexCoord0.xy, i.m_Tangent, i.m_Binormal, i.m_Normal).z, 0); '
        'RemasterSnow(up * up * g_BlendFactor * cover.a, cover.rgb, i.m_TexCoord0.xy * 9, i.m_Tangent.xyz, i.m_Binormal.xyz);')
# library: {original program: (input structure, group, preparation)}. Rock textures repeat about
# every 44 m, mountains every 89 m; sediment passes world position / 5000, one unit is a centimetre.
PROGRAMS = {
    'Cliff': {'PSRock0Main': ('PSRock0In', ROCK, SIDES + ON_ROCK + UV.format('9') + SNOW), 'PSRock1Main': ('PSRock1In', ROCK, ON_ROCK_1 + UV.format('9') + SNOW), 'PSRock2Main': ('PSRock2In', ROCK, UV.format('9')),
              **{f'PSSediment{n}Main': (f'PSSediment{n}In', ROCK, SIDES + (ON_SEDIMENT if n < 2 else '') + WORLD.format('50') + SNOW * (n < 2)) for n in range(4)}},
    'Mountain': {'PSMountain0Main': ('PSMountain0In', ROCK, 'RemasterRockUV(i.m_TexCoord.xy * 15, i.m_Tangent, i.m_Binormal);')},
    'Terrain': {f'PS{n}Main': (f'PS{n}In', GROUND, (ON_PAVING if n == 'BumpLayer' else '') + LAYER.format('i.m_WSView.xyz' if n == 'Layer' else '0') + ' i.m_Weight.y *= 1 - s_Steep;' * (n == 'BumpLayer')) for n in ('Layer', 'BumpLayer', 'ParallaxLayer')},
    'Clutter': {'PSGrassMain': ('PSGrassIn', GROUND, 'RemasterTuft(i.m_TerrainTexCoord.zw * 64);')},  # 64 tiles of 32 m
    'Entity': {**{f'PS{n}Main': ('PSStandardIn', STONE, CRAFT + FLAT + (ON_CUT if 'Alpha' in n else ON_STONE) + PLAYER * ('Player' in n) + DRAWN) for n in (
        'DiffuseNormalSpecularStandard', 'DiffuseNormalSpecularAlphaStandard',
        'DiffuseNormalSpecularPlayerColor', 'DiffuseNormalSpecularAlphaPlayerColor')},
        **{f'PS{n}Main': ('PSStandardIn', STONE, CRAFT.replace('i.m_View.xyz', '0').replace('1);', '0);') + FLAT + DRAWN) for n in ('DiffuseNormalStandard', 'DiffuseNormalAlphaStandard')},
        'PSRoofMain': ('PSRoofIn', STONE, FLAT + ON_STONE + DRAWN), 'PSRoofAlphaMain': ('PSRoofIn', STONE, FLAT + ON_CUT + DRAWN),
        'PSFortificationMain': ('PSFortificationIn', STONE, FLAT_WALL + ON_WALL + DRAWN_WALL), 'PSConstructionSiteMain': ('PSConstructionSiteIn', STONE, FLAT + DRAWN),
        'PSWindowMain': ('PSWindowIn', STONE, 'RemasterGlass(i.m_TexCoord.xy, i.m_Tangent, i.m_Binormal, i.m_Normal, i.m_WSView);')}}


def source_text():
    """Our functions, those of the small objects at their mark."""
    return re.sub(r'(?m)^// props: here.*$', lambda _: PROPS.read_text('ascii'), SOURCE.read_text('ascii'), count=1)


class Compiler:
    """d3dcompiler_47 of Windows."""
    LEGACY, O3 = 1 << 12, 1 << 15
    farm = None  # set by build_data.py: compiles ahead of the parts that wait, every program once

    def __init__(self):
        self.dll = ctypes.WinDLL('d3dcompiler_47')

    @staticmethod
    def _take(blob):
        if not blob:
            return b''
        table = ctypes.cast(ctypes.cast(blob, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
        call = lambda index, result: ctypes.WINFUNCTYPE(result, ctypes.c_void_p)(table[index])(blob)
        data = ctypes.string_at(call(3, ctypes.c_void_p), call(4, ctypes.c_size_t))
        call(2, ctypes.c_ulong)
        return data

    def __call__(self, text, entry, profile='ps_3_0'):
        return self.farm.program(self, text, entry, profile) if self.farm else self.compile(text, entry, profile)

    def expect(self, text, entries, profile='ps_3_0'):
        """Tell the farm what will be asked for. Only a hint: a wrong one costs time, nothing else."""
        for entry in entries if self.farm else ():
            self.farm.expect(self, text, entry, profile)

    def preprocessed(self, text):
        """The words the compiler really sees. The vendor variants differ in names it never reads."""
        code, errors, raw = ctypes.c_void_p(), ctypes.c_void_p(), text.encode('latin1')
        result = self.dll.D3DPreprocess(raw, ctypes.c_size_t(len(raw)), b'remaster', None, None, ctypes.byref(code), ctypes.byref(errors))
        data, _ = self._take(code), self._take(errors)
        return None if result < 0 or not data else b' '.join(re.sub(rb'(?m)^#line.*$', b'', data).split())

    def compile(self, text, entry, profile='ps_3_0'):
        code, errors, raw = ctypes.c_void_p(), ctypes.c_void_p(), text.encode('latin1')
        result = self.dll.D3DCompile(raw, ctypes.c_size_t(len(raw)), b'remaster', None, None, entry.encode(), profile.encode(), self.LEGACY | self.O3, 0, ctypes.byref(code), ctypes.byref(errors))
        data, message = self._take(code), self._take(errors).decode('latin1')
        if result & 0xffffffff == 0x8007000E:  # may pass: build_data.py tries again
            raise MemoryError(entry)
        if result < 0 or not data:
            raise ValueError(entry + ': ' + '; '.join(line.rsplit('\\', 1)[-1] for line in message.splitlines() if 'error' in line)[:600])
        return data

    def listing(self, code):
        text = ctypes.c_void_p()
        if self.dll.D3DDisassemble(code, ctypes.c_size_t(len(code)), 0, None, ctypes.byref(text)) < 0:
            raise ValueError('Program cannot be read.')
        return self._take(text).decode('latin1').rstrip('\0')


def flatten(name, read, seen=()):
    if name in seen:
        raise ValueError('Cyclic include.')
    return re.sub(r'(?m)^[ \t]*#include[ \t]+"([\w.]+)"[^\n]*', lambda m: flatten(m[1], read, (*seen, name)), finite(read(name)))


def finite(text):
    """The game's mist raises a term that can be negative to -1.5 and multiplies with colours some weathers set to zero.
    Direct3D 9 takes the amount and 0 there; D3D9On12 gives no number, which draws black. The limit as in on12_fog_finite.h."""
    return re.sub(r'\bpow\(([^;(),]+), *-1\.5f\)', r'min(pow(abs(\1), -1.5f), 1e6f)', text)


def compose(text, define, own, programs, part):
    """Player's helpers, own functions, player's programs, own entries."""
    first = re.search(r'(?m)^struct\s', text)
    if not first:
        raise ValueError('Shader source has another shape.')
    entries = ''.join(f'\nfloat4 Remaster_{name}({kind} i) : COLOR\n{{\n    {prepare}\n    return {name}(i);\n}}\n' for name, (kind, _, prepare) in programs.items())
    return (f'#define {define}\n#define HIGH\n' + (f'#define REMASTER_{part}\n' if part else '') + text[:first.start()] + '\n' + own + '\n' + text[first.start():] + entries)


def inspect(listing):
    """Registers a program declares or uses: a replacement may add only s12 to s14 and c216 to c223."""
    body = '\n'.join(line for line in listing.splitlines() if not line.strip().startswith('//'))
    if 'ps_3_0' not in body:
        raise ValueError('Not a ps_3_0 program.')
    return dict(samplers=sorted({int(n) for n in re.findall(r'dcl_\w+ s(\d+)', body)}), constants=sorted({int(n) for n in re.findall(r'\bc(\d+)\b', body)}
                - {int(n) for n in re.findall(r'(?m)^\s*def c(\d+)', body)}), inputs=sorted(re.findall(r'(dcl_\w+) v\d+', body)),
                instructions=sum(1 for line in body.splitlines() if re.match(r'\s*[a-z]', line) and not re.match(r'\s*(ps_|dcl|def)', line)))


def pack(pairs, programs):
    """pairs: {(vs, ps): (program index, group)}; programs: [bytes]."""
    if not pairs or any(not 0 <= index < len(programs) or group not in (ROCK, STONE, GROUND) for index, group in pairs.values()):
        raise ValueError('Invalid material table.')
    body = b''.join(PAIR.pack(*key, *pairs[key]) for key in sorted(pairs))
    at, table = 0, b''
    for code in programs:
        table += PROGRAM.pack(at, len(code), hashlib.sha256(code).digest())
        at += len(code)
    body += table + b''.join(programs)
    return HEADER.pack(MAGIC, 1, len(pairs), len(programs), len(body), hashlib.sha256(body).digest()) + body


def unpack(raw):
    magic, version, pairs, programs, size, pin = HEADER.unpack_from(raw)
    body = raw[HEADER.size:]
    if magic != MAGIC or version != 1 or len(body) != size or hashlib.sha256(body).digest() != pin:
        raise ValueError('Damaged material file.')
    start = pairs * PAIR.size
    data = start + programs * PROGRAM.size
    table = [PROGRAM.unpack_from(body, start + n * PROGRAM.size) for n in range(programs)]
    codes = [body[data + a:data + a + n] for a, n, _ in table]
    if any(hashlib.sha256(c).digest() != t[2] for c, t in zip(codes, table)):
        raise ValueError('Damaged material program.')
    return {(v, p): (i, g) for v, p, i, g in (PAIR.unpack_from(body, n * PAIR.size) for n in range(pairs))}, codes


def build(archive, own=None, samples=None):
    """(materials.bin, report); samples collects one original pair and its input structure per program. Pairs and programs for the three vendor variants at high quality."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = source_text() if own is None else own
    source, compiler = assets_inventory.Source(archive), Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, programs, report, made = {}, [], {}, {}  # made: the vendor variants share most originals
    try:
        texts = {(vendor, library): compose(flatten(library + '.inc', read), define, own, wanted, dict(Cliff='ROCK', Mountain='ROCK', Entity='STONE', Terrain='GROUND', Clutter='TUFT').get(library, ''))
                 for vendor, define in FLAVORS.items() for library, wanted in PROGRAMS.items()}
        for library, wanted in PROGRAMS.items():
            compiler.expect(texts[next(iter(FLAVORS)), library], ['Remaster_' + name for name in wanted])
        for vendor, define in FLAVORS.items():
            for library, wanted in PROGRAMS.items():
                family = scene.Family(source.archive, f'Graphics/Shaders/{library}_{vendor}_High.ShaderLib', source.read)
                text = texts[vendor, library]
                for record in family.records:
                    body = family.body(record)[2].decode('latin1')
                    name = re.search(r'ps_function\s*=\s*"(\w+)"', body)
                    if not name or name[1] not in wanted:
                        continue
                    name, original = name[1], family.pixel(record).code
                    known_as = name, key(original)
                    if known_as not in made:
                        code = assets.executable(compiler(text, 'Remaster_' + name))
                        old, new = inspect(compiler.listing(original)), inspect(compiler.listing(code))
                        if (not set(new['samplers']) <= {*old['samplers'], 12, 13, 14} or not set(new['constants']) <= {*old['constants'], *range(216, 224), 186, 187, 199, 203}
                                or not set(new['inputs']) <= set(old['inputs']) or max(old['samplers']) >= 12 or max(old['constants']) >= 186):
                            raise ValueError(f'{name} needs more than the original offers.')
                        if code not in programs:
                            programs.append(code)
                        made[known_as] = programs.index(code)
                        report.setdefault(name, dict(instructions=[old['instructions'], new['instructions']], pairs=0))
                    vertex = sources.vertex(family, record)
                    if not scene.compatible(vertex, original) or not scene.compatible(vertex, programs[made[known_as]]):
                        raise ValueError('Shader pair does not fit.')
                    entry = made[known_as], wanted[name][1]
                    if samples is not None and name not in samples:
                        fields = re.search(r'struct\s+' + wanted[name][0] + r'\s*\{(.*?)\}', text, re.S)[1]
                        samples[name] = vertex, original, re.findall(r'(float\d?)\s+(\w+)\s*:\s*(\w+)', re.sub('//.*', '', fields)), wanted[name][1]
                    # Roof and standard programs can be the same words: the same replacement then serves both.
                    known = pairs.setdefault((key(vertex), key(original)), entry)
                    if programs[known[0]] != programs[entry[0]]:
                        raise ValueError('One original pair has two replacements.')
                    report[name]['pairs'] += known is entry
    finally:
        source.close()
    raw = pack(pairs, programs)
    unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def noise(size, cells, seed):
    """Periodic gradient noise."""
    import numpy as np
    angle = np.random.default_rng(seed).random((cells, cells)) * 2 * np.pi
    at = np.arange(size) * cells / size
    i, f = np.floor(at).astype(int), at % 1
    s = f * f * f * (f * (f * 6 - 15) + 10)
    x, y, value = f[None, :], f[:, None], 0
    for dy in (0, 1):
        for dx in (0, 1):
            a = angle[np.ix_((i + dy) % cells, (i + dx) % cells)]
            value = value + (np.cos(a) * (x - dx) + np.sin(a) * (y - dy)) * (s if dx else 1 - s)[None, :] * (s if dy else 1 - s)[:, None]
    return value * 1.5


def facets(size, cells, seed):
    """Periodic broken plates: (height, distance to the nearest crack)."""
    import numpy as np
    rng = np.random.default_rng(seed)
    points, tilt, level = rng.random((cells, cells, 2)), rng.normal(size=(cells, cells, 2)), rng.random((cells, cells))
    warp = [noise(size, cells, seed + n) * .5 + noise(size, cells * 3, seed + 5 + n) * .2 for n in (1, 2)]
    axis = np.arange(size) * cells / size
    x, y = axis[None, :] + warp[0], axis[:, None] + warp[1]
    ix, iy = np.floor(x).astype(int), np.floor(y).astype(int)
    first, second, height = np.full((size, size), 9.), np.full((size, size), 9.), np.zeros((size, size))
    for dy in range(-2, 3):
        for dx in range(-2, 3):
            cx, cy = (ix + dx) % cells, (iy + dy) % cells
            px, py = x - (ix + dx + points[cy, cx, 0]), y - (iy + dy + points[cy, cx, 1])
            d = np.hypot(px, py)
            near = d < first
            second = np.where(near, first, np.minimum(second, d))
            height = np.where(near, level[cy, cx] + (tilt[cy, cx, 0] * px + tilt[cy, cx, 1] * py) * .5, height)
            first = np.minimum(first, d)
    return height, second - first


def rock(size=1024, seed=7):
    """The one own texture: HxWx4 bytes. Broken stone from about 1 m down to centimetres (6 m repeat)."""
    import numpy as np
    big, crack = facets(size, 6, seed)
    small, fine = facets(size, 17, seed + 20)
    open_ = lambda d, w: np.clip(d / w, 0, 1) ** .5
    grain = sum(noise(size, c, seed + 40 + n) * a for n, (c, a) in enumerate(((12, .5), (24, .35), (48, .25), (96, .16), (192, .1))))
    height = big * .55 + small * .22 + open_(crack, .16) * .5 + open_(fine, .2) * .16 + grain * .5
    # Slopes across cracks would be spikes: a light blur keeps them within reach of one texel.
    for axis in (0, 1):
        height = (np.roll(height, 1, axis) + 2 * height + np.roll(height, -1, axis)) / 4
    dx, dy = ((np.roll(height, -1, a) - np.roll(height, 1, a)) * size / 2 for a in (1, 0))
    scale = 1 / (3 * np.sqrt((dx ** 2 + dy ** 2).mean()))
    slope = np.tanh(np.stack([-dx, dy], -1) * scale * 1.2)
    unit = lambda v: (v - v.mean()) / v.std()
    tone = unit(big * .5 + small * .3 + grain * 1.1 + noise(size, 3, seed + 60) * .7)
    sky = open_(crack, .22) * .6 + open_(fine, .25) * .4
    image = np.stack([slope[..., 0] / 2, slope[..., 1] / 2, np.tanh(tone * .55) * .45, (sky - sky.mean()) * .8], -1)
    image -= image.mean((0, 1))
    return np.clip(np.rint((image + .5) * 255), 0, 255).astype(np.uint8)


def grass(size=1024, seed=11, strokes=24000):
    """Own texture, 8 m repeat: painted tufts, dark at the root and light at the tip."""
    import numpy as np
    rng = np.random.default_rng(seed)
    lean, patch = noise(size, 5, seed + 1), noise(size, 9, seed + 2)
    tone, height = np.full((size, size), -.9, np.float32), np.zeros((size, size), np.float32)
    at = rng.random((strokes, 2)) * size
    for (x, y), a, b, c, d in zip(at, rng.normal(size=strokes), rng.random(strokes), rng.normal(size=strokes), rng.random(strokes)):
        iy, ix = int(y), int(x)
        angle, length, width = 2.6 * lean[iy, ix] + a * .55 - 1.5, 20 + 34 * b, 3 + 4 * d
        cx, cy, half = np.cos(angle), np.sin(angle), int(length + 4)
        gx, gy = np.arange(ix - half, ix + half + 1), np.arange(iy - half, iy + half + 1)
        px, py = gx[None, :] - x, gy[:, None] - y
        s, w = (px * cx + py * cy) / length, np.abs(px * cy - py * cx)
        inside = (s > 0) & (s < 1) & (w < width * (1 - s * .75))
        rows, cols = np.nonzero(inside)
        v = s[rows, cols]
        rows, cols = gy[rows] % size, gx[cols] % size
        level = v * (.75 + .25 * b) + .35 * patch[iy, ix]
        over = level > height[rows, cols] - .25
        rows, cols, v, level = rows[over], cols[over], v[over], level[over]
        tone[rows, cols], height[rows, cols] = -.5 + .95 * v + .45 * c + .8 * patch[iy, ix], level
    return relief(height, tone + .7 * noise(size, 4, seed + 3), .5, 2)


def soil(size=1024, seed=23, stones=2600):
    """Own texture, 8 m repeat: clods, trodden hollows and scattered small stones."""
    import numpy as np
    rng = np.random.default_rng(seed)
    clod, gap = facets(size, 22, seed)
    lumps = sum(noise(size, c, seed + 40 + n) * a for n, (c, a) in enumerate(((5, .9), (11, .9), (23, .55), (47, .3), (95, .16), (190, .08))))
    height = lumps * .55 + (clod * .3 + np.clip(gap / .2, 0, 1) ** .5 * .35) * np.clip(.5 + 1.6 * noise(size, 6, seed + 9), 0, 1)
    tone = lumps * .8 + clod * .25 - .35 * (1 - np.clip(gap / .15, 0, 1)) * np.clip(.5 + 1.6 * noise(size, 6, seed + 9), 0, 1)
    where = noise(size, 7, seed + 5)
    for x, y, a, b, c, d in zip(*(rng.random((2, stones)) * size), rng.random(stones), rng.random(stones), rng.random(stones), rng.normal(size=stones)):
        if where[int(y), int(x)] < -.15 + .5 * d:
            continue
        r, half = 2.5 + 9 * a ** 3, 14
        gx, gy = np.arange(int(x) - half, int(x) + half + 1), np.arange(int(y) - half, int(y) + half + 1)
        px, py, t = gx[None, :] - x, gy[:, None] - y, b * 3.14
        q = ((px * np.cos(t) + py * np.sin(t)) / r) ** 2 + ((py * np.cos(t) - px * np.sin(t)) / (r * (.6 + .4 * c))) ** 2
        rows, cols = np.nonzero(q < 1)
        dome = np.sqrt(1 - q[rows, cols])
        rows, cols = gy[rows] % size, gx[cols] % size
        height[rows, cols] += dome * r * .07
        tone[rows, cols] = .55 + .4 * d + .5 * dome
    return relief(height, tone, .5, 2)


def textures():
    """Name, picture and mip contrast of every own texture."""
    return ('rock', rock(), 0), ('grass', grass(), .4), ('soil', soil(), .4)


def relief(height, tone, contrast, blur):
    """Height and tone to the bytes of a detail texture: slope x, slope y, tone, height; every mean .5."""
    import numpy as np
    for axis in (0, 1) * blur:
        height = (np.roll(height, 1, axis) + 2 * height + np.roll(height, -1, axis)) / 4
    dx, dy = ((np.roll(height, -1, a) - np.roll(height, 1, a)) for a in (1, 0))
    slope = np.tanh(np.stack([-dx, dy], -1) * .4 / np.sqrt((dx ** 2 + dy ** 2).mean()))
    unit = lambda v: (v - v.mean()) / v.std()
    image = np.stack([slope[..., 0] / 2, slope[..., 1] / 2, np.tanh(unit(tone) * contrast) * .45, np.tanh(unit(height) * .55) * .45], -1)
    image -= image.mean((0, 1))
    return np.clip(np.rint((image + .5) * 255), 0, 255).astype(np.uint8)


def chain(image, keep=0):
    """All mip levels, box filter, bytes in D3DFMT_A8R8G8B8 order. keep: share of the contrast
    lost by averaging that the next smaller levels get back, so that detail stays visible at the
    normal playing distance; from 32 texels down the levels fade to flat."""
    import numpy as np
    level, out = image.astype(np.float32), []
    if keep:
        first = level.std((0, 1))
        while True:
            side = level.shape[0]
            gain = np.clip((first / np.maximum(level.std((0, 1)), 1e-3)) ** keep, 1, 3) * min(1, side / 64)
            out.append(np.clip(np.rint((127.5 + (level - 127.5) * gain)[..., [2, 1, 0, 3]]), 0, 255).astype(np.uint8).tobytes())
            if side == 1:
                return b''.join(out)
            level = level.reshape(side // 2, 2, side // 2, 2, 4).mean((1, 3))
    while True:
        out.append(np.clip(np.rint(level[..., [2, 1, 0, 3]]), 0, 255).astype(np.uint8).tobytes())
        if level.shape[0] == 1:
            return b''.join(out)
        level = level.reshape(level.shape[0] // 2, 2, level.shape[1] // 2, 2, 4).mean((1, 3))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    for name in ('build', 'texture'):
        one = commands.add_parser(name)
        one.add_argument('--output', type=Path, required=True)
        if name == 'build':
            one.add_argument('--archive', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    if args.command == 'build':
        raw, report = build(args.archive)
        args.output.mkdir(parents=True)
        (args.output / 'materials.bin').write_bytes(raw)
        (args.output / 'materials.private.json').write_text(json.dumps(report, indent=1))
        print(json.dumps(report, indent=1))
    else:
        from PIL import Image
        args.output.mkdir(parents=True)
        for kind, image, keep in textures():
            (args.output / f'{kind}.bin').write_bytes(struct.pack('<8s2I', b'S7ROCK01', image.shape[0], 11) + chain(image, keep))
            for n, name in enumerate(('slope-x', 'slope-y', 'tone', 'last')):
                Image.fromarray(image[..., n]).save(args.output / f'{kind}-{name}.png')
            print(kind, image.mean((0, 1)).round(1), image.std((0, 1)).round(1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
