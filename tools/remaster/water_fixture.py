r"""Build and run the water fixture (docs/REMASTER-WATER.md).

    python tools/remaster/lease.py run --holder W1 -- python tools/remaster/water_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/water/fixture-01

Draws an own plane of water with the player's original programs and the
replacements on the product's D3D9On12 runtime. The output holds compiled game
programs: private.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import materials
import materials_fixture
import water

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]
SAMPLES = ('RiverColor-NV_High', 'BorderColor-NV_High', 'RiverColor-NV_Medium')
# Replaced only while the additions are on.
MORE = ('OceanWater-NV_High', 'WaterfallShader-NV_High', 'WaterShader-NV_High', 'Lava-NV_High', 'OceanWater-NV_Medium')

# Own vertex program: a plane of water at height 0. c12-c15 view-projection columns, c16 eye.
VERTEX = '''float4 m[4] : register(c12); float4 eye : register(c16);
struct Out {{ {fields} }};
Out Main(float2 at : POSITION)
{{
    Out o; float3 world = float3(at, 0); float4 p = m[0] * at.x + m[1] * at.y + m[3];
    float4 screen = float4((p.xy * float2(1, -1) + p.w) * .5, p.w / 1e6, p.w);
    {body}
    return o;
}}'''
RIVER = dict(m_Position='p', m_WaterColor='float4(.42, .55, .67, 1)', m_PSPosition='screen', m_WSPosition='world', m_ViewDirection='float4(normalize(world - eye.xyz), 1)',
             m_TexCoord='float4(at / 1024, .1, .1)', m_ReflValues='float4(1, 0, 0, 0)', m_FlowDirection1='float3(.2, .2, .28)', m_Misc='float4(.9, .64, .83, 0)', m_Scattering='float3(0, 0, 0)', m_Extinction='float4(1, 1, 1, 1)')
BORDER = dict(RIVER, m_TexCoord='at / 1024', m_MaskUV='float2(.3, .3)')
VIEW = 'world - eye.xyz'
OCEAN = dict(m_Position='p', t0='at.xyxy / 1000', t1='at.xyxy / 1000', t2='at.xyxy / 5000', t3='screen', t4=VIEW, t5='float4(screen.z, 0, 0, 0)', t6='float3(0, 0, 0)', t7='float4(1, 1, 1, 1)', n='float3(0, 0, 1)', t8='float4(world, 1)')
FALLS = dict(m_Position='p', t0='float3(1, 0, 0)', t1='float3(0, 0, -1)', t2='float3(0, -1, 0)', t3='float4(eye.xyz - world, 0)', t4='at.xyxy / 1000', t5='screen', t6='float4(0, 0, 0, 0)', t7='float2(1, .1)', t8='float4(0, 0, 0, 0)')
BASIN = dict(m_Position='p', c='float4(0, .2, .4, .4)', t0='float3(at / 150, screen.z)', t1='float4(eye.xyz - world, 0)', t2='screen', t3='float3(0, 0, 0)', t4='float4(0, 0, 0, 0)')
LAVA = dict(m_Position='p', t0='world', t1='at / 2048', t2='float3(.4, .3, .5)', t3='float4(.1, 0, 0, 0)', t4='float3(0, 0, 0)', t5='float4(1, 1, 1, 1)')


def vertex(fields, values):
    return VERTEX.format(fields=' '.join(f'{kind} {name} : {semantic};' for kind, name, semantic in fields), body=' '.join(f'o.{name} = {values[name]};' for _, name, _ in fields))


FIELDS = dict(
    River=[('float4', 'm_Position', 'POSITION'), ('float4', 'm_WaterColor', 'COLOR0'), ('float4', 'm_PSPosition', 'TEXCOORD0'), ('float3', 'm_WSPosition', 'TEXCOORD1'), ('float4', 'm_ViewDirection', 'TEXCOORD2'), ('float4', 'm_TexCoord', 'TEXCOORD3'),
           ('float4', 'm_ReflValues', 'TEXCOORD4'), ('float3', 'm_FlowDirection1', 'TEXCOORD5'), ('float4', 'm_Misc', 'TEXCOORD6'), ('float3', 'm_Scattering', 'TEXCOORD7'), ('float4', 'm_Extinction', 'TEXCOORD8')],
    Border=[('float4', 'm_Position', 'POSITION'), ('float4', 'm_PSPosition', 'TEXCOORD0'), ('float3', 'm_WSPosition', 'TEXCOORD1'), ('float2', 'm_TexCoord', 'TEXCOORD3'), ('float3', 'm_Scattering', 'TEXCOORD4'), ('float4', 'm_Extinction', 'TEXCOORD5'), ('float2', 'm_MaskUV', 'TEXCOORD6')],
    Ocean=[('float4', 'm_Position', 'POSITION'), *((f'float{3 if n in (4, 6) else 4}', f't{n}', f'TEXCOORD{n}') for n in range(9)), ('float3', 'n', 'NORMAL')],
    Falls=[('float4', 'm_Position', 'POSITION'), *((f'float{size}', f't{n}', f'TEXCOORD{n}') for n, size in enumerate((3, 3, 3, 4, 4, 4, 4, 2, 4)))],
    Basin=[('float4', 'm_Position', 'POSITION'), ('float4', 'c', 'COLOR0'), *((f'float{size}', f't{n}', f'TEXCOORD{n}') for n, size in enumerate((3, 4, 4, 3, 4)))],
    Lava=[('float4', 'm_Position', 'POSITION'), *((f'float{size}', f't{n}', f'TEXCOORD{n}') for n, size in enumerate((3, 2, 3, 4, 3, 4)))])


def prepare(archive, output):
    output.mkdir(parents=True)
    samples = {}
    raw, _ = water.build(archive, samples=samples)
    (output / 'water.bin').write_bytes(raw)
    (output / 'detail.bin').write_bytes(water.texture()[0])
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    compiler = materials.Compiler()
    kinds = dict(RiverColor=('River', RIVER), BorderColor=('Border', BORDER), OceanWater=('Ocean', OCEAN), WaterfallShader=('Falls', FALLS), WaterShader=('Basin', BASIN), Lava=('Lava', LAVA))
    for n, name in enumerate(SAMPLES + MORE):
        entry, values = kinds[name.split('-')[0]]
        for suffix, data in (('vs', samples[name][0]), ('ps', samples[name][1]), ('own', compiler(vertex(FIELDS[entry], values), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    for suffix, data in zip(('vs', 'ps'), samples['Rain-NV_High']):
        (output / f'rain.{suffix}').write_bytes(data)
    (output / 'list.txt').write_text('\n'.join(SAMPLES + MORE) + '\n')
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'water_fixture.cpp'), f'/Fe:{output / "water_fixture.exe"}',
                    f'/Fo:{output / "water_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--adapter', default='RX 9070 XT', help='part of the description of the graphics card')
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    if not (output / 'water_fixture.exe').exists():
        prepare(args.archive, output)
    result = subprocess.run([str(output / 'water_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output), args.adapter], capture_output=True, text=True, timeout=600)
    (output / 'result.txt').write_text(result.stdout)
    print(f'exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())
