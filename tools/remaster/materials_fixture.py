r"""Build and run the material fixture (docs/REMASTER-MATERIALS.md).

    python tools/remaster/lease.py run --holder T1 -- python tools/remaster/materials_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/materials/fixture-01

Runs the player's original programs and their replacements on the product's
D3D9On12 runtime, over an own mesh and own textures. The output holds compiled
game programs: private.
"""
import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card
import materials
import units

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]

# Own vertex program: a wavy wall. c0: metres across and down, offset; c1: tilt, how far the view lies along the wall, stretch of the picture less 1.
VERTEX = '''float4 c0 : register(c0); float4 c1 : register(c1);
struct Out {{ {fields} }};
Out Main(float2 at : POSITION)
{{
    Out o; float2 m = at * c0.xy + c0.zw; float w = 1 + c1.x * at.y;
    m = (at + float2(0, 0)) * c0.xy + c0.zw;
    float3 normal = normalize(float3(-.55 + .35 * sin(m.x * .21), -.6 + .3 * cos(m.y * .17), .45 + .25 * sin(m.x * .13 + m.y * .19)));
    float3 tangent = normalize(cross(float3(0, 0, 1), normal)), binormal = cross(normal, tangent);
    float3 world = float3(m.x * 70, -m.x * 70, -m.y * 100), view = normalize(lerp(float3(.4, -.8, .75), float3(.489, -.946, .203), c1.y)) * 9000 - float3(at.x * c0.x * 70, -at.x * c0.x * 70, -at.y * c0.y * 100);
    float3 weight = max(0, pow(max(0, abs(normal) - .2) * 7, 3)); weight /= dot(weight, 1);
    float2 uv = m / 44 / float2(1 + c1.z, 1); float4 screen = float4(at.x * .5 + .5, at.y * .5 + .5, 0, 1), position = float4(at.x * w, -at.y * w, .5 * w, w);
    {body}
    return o;
}}'''
VALUES = dict(m_VisibilityThreshold='1', m_Position='position', m_Tangent='float4(tangent, 0)', m_Binormal='float4(binormal, 0)', m_Normal='float4(normal, 0)', m_View='float4(view, 0)',
              m_Weight='float4(weight, 0)', m_TexCoord0='float4(uv, uv * 12)', m_TexCoord='float4(uv, uv * 12)', m_TexCoord1='float4(world * .0002, 0)', m_TexCoord2='float4(uv * 4, 1, 1)',
              m_WSPosition='float4(world, 1)', m_PlayerColor='float4(.7, .2, .1, 1)', m_ScreenProjectionCoord='screen', m_ScreenCoord='screen',
              m_ShadowTexCoord='float4(screen.xy * 3, .4, 1)', m_ShadowCoord='float4(screen.xy * 3, .4, 1)', m_ColorMark='float4(.01, .02, 0, 0)', m_FogValues='float4(0, 0, 0, 1)',
              m_ColorModifier='float3(.5, .5, .5)', m_TSLight='float3(.35, .3, .89)', m_TSView='mul(float3x3(tangent, binormal, normal), view)', m_WSView='float4(view, 1)', m_WSTangent='tangent',
              m_WSBinormal='binormal', m_WSNormal='normal', m_SSAOCoord='screen.xyw', m_TerrainTexCoord='float4(uv * .05, uv * .02)')
WIDTH = dict(float='x', float2='xy', float3='xyz', float4='xyzw')


def vertex(fields):
    return VERTEX.format(fields=' '.join(f'{kind} {name} : {semantic};' for kind, name, semantic in fields),
                         body=' '.join(f'o.{name} = ({VALUES[name]}).{WIDTH[kind]};' for kind, name, semantic in fields))


def picture():
    """Own noise for every texture of the game's programs: normals in alpha and green stay below unit length."""
    import numpy as np
    layers = [sum(materials.noise(1024, c, 90 + n * 10 + k) / (k + 1.5) for k, c in enumerate((4, 16, 64, 160))) for n in range(4)]
    image = np.stack([np.clip(l / l.std() * a + m, 0, 1) for l, a, m in zip(layers, (.12, .12, .1, .12), (.55, .5, .45, .5))], -1)
    return struct.pack('<8s2I', b'S7ROCK01', 1024, 11) + materials.chain(np.rint(image * 255).astype(np.uint8))


CRAFTS = dict(cart='Units/T_Merchant_Cart', ship='Doodads/D_Ship')


def crafts(archive, output):
    """The game's own pictures of cart and ship for the mode `craft`: private like the programs."""
    import io
    import numpy as np
    from PIL import Image
    import assets_inventory
    source = assets_inventory.Source(archive)
    try:
        for name, base in CRAFTS.items():
            for part in 'DNM':
                data = source.read(f'Graphics/Textures/{base}_{part}_l3.dds')
                image = np.asarray(Image.open(io.BytesIO(data)).convert('RGBA').resize((1024, 1024), Image.BOX))
                (output / f'{name}-{part.lower()}.bin').write_bytes(struct.pack('<8s2I', b'S7ROCK01', 1024, 11) + materials.chain(image))
    finally:
        source.close()


DRESS = {'b_residence': 'PSDiffuseNormalSpecularStandardMain', 'b_lodge': 'PSDiffuseNormalSpecularStandardMain', 's_church': 'PSDiffuseNormalSpecularStandardMain', 's_storehouse_01': 'PSDiffuseNormalSpecularStandardMain',
         'g_shingle_roof_01': 'PSRoofMain', 'b_castleforgeconstruction': 'PSDiffuseNormalSpecularStandardMain', 'w_ironminershut': 'PSConstructionSiteMain',
         'doodads/d_tools_goods': 'UnitsSurfaceSpecular'}  # a program of units.py, which borrows the surfaces


def dress(archive, output):
    """Pictures of houses for the mode `surfaces`, down to the game's own smallest level."""
    import io
    import numpy as np
    from PIL import Image
    import assets_inventory
    import material_classes
    source = assets_inventory.Source(archive)
    try:
        names = {name.lower(): name for name in source.names('.dds')}
        for number, path in enumerate(DRESS):
            folder, name = ('buildings/' + path).split('/')[-2:]
            for part in 'dnm':
                files = [names[f'graphics/textures/{folder}/{name}_{part}{end}.dds'] for end in ('_l3', '_l2', '_l1', '_l0', '') if f'graphics/textures/{folder}/{name}_{part}{end}.dds' in names]
                image = np.asarray(Image.open(io.BytesIO(source.read(files[0]))).convert('RGBA').resize((1024, 1024), Image.BOX))
                # The colour ends with the last level of one of the game's files: each file is known by its own.
                *_, last = material_classes.levels(source.read(files[number % len(files)]))
                count = 1024 // last[1] if part == 'd' else 32
                count = count.bit_length()
                chain = materials.chain(image)[:sum((1024 >> n) ** 2 * 4 for n in range(count - (part == 'd')))]
                if part == 'd':
                    small = np.array(material_classes.decode(*last), np.uint8).reshape(last[2], last[1], 3).repeat(last[1] // last[2], 0)
                    chain += np.dstack([small[..., ::-1], np.full(small.shape[:2], 255, np.uint8)]).tobytes()
                (output / f'{name}-{part}.bin').write_bytes(struct.pack('<8s2I', b'S7ROCK01', 1024, count) + chain)
    finally:
        source.close()
    raw, _ = material_classes.build(archive)
    (output / 'classes.bin').write_bytes(raw)
    import surfaces
    (output / 'surfaces.bin').write_bytes(surfaces.texture())
    (output / 'dress.txt').write_text(''.join(f'{name.split("/")[-1]} {program} {material_classes.SCALE["textures/" + "/".join(("buildings/" + name).split("/")[-2:]) + "_d"]}\n' for name, program in DRESS.items()))


def prepare(archive, output):
    output.mkdir(parents=True)
    samples = {}
    raw, report = materials.build(archive, samples=samples)
    (output / 'materials.bin').write_bytes(raw)
    for kind, image, keep in materials.textures():
        (output / f'{kind}.bin').write_bytes(struct.pack('<8s2I', b'S7ROCK01', 1024, 11) + materials.chain(image, keep))
    (output / 'noise.bin').write_bytes(picture())
    crafts(archive, output)
    dress(archive, output)
    compiler = materials.Compiler()
    for n, (name, (vs, ps, fields, group)) in enumerate(samples.items()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(fields), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    (output / 'list.txt').write_text(''.join(f'{name} {row[3]}\n' for name, row in samples.items()))
    (output / 'report.private.json').write_text(json.dumps(report, indent=1))
    borrowers = {}
    (output / 'units.bin').write_bytes(units.build(archive, samples=borrowers)[0])
    for name in ('UnitsSurfaceSpecular', 'UnitsSurfacePlain'):
        for suffix, data in (('vs', borrowers[name][0]), ('ps', borrowers[name][1]), ('own', compiler(vertex(units.fields(archive)), 'Main', 'vs_3_0'))):
            (output / f'{name}.{suffix}').write_bytes(data)
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'materials_fixture.cpp'), f'/Fe:{output / "materials_fixture.exe"}',
                    f'/Fo:{output / "materials_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--mode', choices=('check', 'craft', 'surfaces', 'streaks', 'shimmer', 'cost'), action='append')
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    if not (output / 'materials_fixture.exe').exists():
        prepare(args.archive, output)
    code = 0
    for mode in args.mode or ('check', 'craft', 'surfaces', 'streaks', 'shimmer', 'cost'):
        result = subprocess.run([str(output / 'materials_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output), mode], env=fixture_card.environment(args.card, output / 'materials_fixture.exe'), capture_output=True, text=True, timeout=600)
        (output / f'{mode}.txt').write_text(result.stdout)
        print(f'[{mode}] exit {result.returncode}\n{result.stdout}{result.stderr}')
        code = code or result.returncode
    return code


if __name__ == '__main__':
    sys.exit(main())
