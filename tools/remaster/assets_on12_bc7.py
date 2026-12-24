r"""Proposal: let the app-local D3D9On12 runtime offer BC7 textures ('BC7 ' FOURCC).

    python tools/remaster/assets_on12_bc7.py work/assets/on12-bc7 --archive-cache work/<...>/archives --dependency-cache work/<...>/dependencies

D3D9 itself has no BC7; the Windows runtime passes unknown FOURCC formats that
the driver lists. The mapping layer already carries BC4 and BC5 that way, and
BC7 has the same 16 bytes per 4x4 block as BC5. This module holds the edits and
builds a private runtime with them; the product runtime is not changed
(docs/REMASTER-ASSETS.md, patch proposal).
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

# Same form as tools/graphics_lab/on12_product_patch.py; each context occurs once.
EDITS = {
    'include/pch.h': [(
        "    const D3DFORMAT D3DFMT_ATI2 = D3DFORMAT(MAKEFOURCC('A', 'T', 'I', '2'));\r\n",
        "    const D3DFORMAT D3DFMT_ATI2 = D3DFORMAT(MAKEFOURCC('A', 'T', 'I', '2'));\r\n"
        "    const D3DFORMAT D3DFMT_BC7 = D3DFORMAT(MAKEFOURCC('B', 'C', '7', ' ')); // WePlay texture overrides\r\n")],
    'include/9on12Util.h': [
        ('        case D3DFMT_ATI2:\r\n        case D3DFMT_ATI1:\r\n        case D3DFMT_INTZ:\r\n',
         '        case D3DFMT_BC7:\r\n        case D3DFMT_ATI2:\r\n        case D3DFMT_ATI1:\r\n        case D3DFMT_INTZ:\r\n'),
        ('        case D3DFMT_ATI2:\r\n            return DXGI_FORMAT_BC5_UNORM;\r\n',
         '        case D3DFMT_ATI2:\r\n            return DXGI_FORMAT_BC5_UNORM;\r\n        case D3DFMT_BC7:\r\n            return DXGI_FORMAT_BC7_UNORM;\r\n'),
        ('        case D3DFMT_DXT5:\r\n        case D3DFMT_MULTI2_ARGB8:\r\n',
         '        case D3DFMT_DXT5:\r\n        case D3DFMT_BC7:\r\n        case D3DFMT_MULTI2_ARGB8:\r\n')],
    'include/9on12Adapter.h': [('static const UINT MAX_SURFACE_FORMATS = 48;', 'static const UINT MAX_SURFACE_FORMATS = 49;')],
    'src/9on12Adapter.cpp': [(
        '            { D3DFMT_ATI2, D3DFORMAT_OP_SRGBREAD | D3DFORMAT_OP_PIXELSIZE, 0, BPP_FOR_IHV_BLOCK_COMPRESSED_FORMATS }, // A.K.A BC5\r\n',
        '            { D3DFMT_ATI2, D3DFORMAT_OP_SRGBREAD | D3DFORMAT_OP_PIXELSIZE, 0, BPP_FOR_IHV_BLOCK_COMPRESSED_FORMATS }, // A.K.A BC5\r\n'
        '            { D3DFMT_BC7, D3DFORMAT_OP_SRGBREAD | D3DFORMAT_OP_PIXELSIZE, 0, BPP_FOR_IHV_BLOCK_COMPRESSED_FORMATS },\r\n')],
}


def patched(name, raw):
    value = raw.decode('utf-8')
    for before, after in EDITS[name]:
        if value.count(before) != 1:
            raise ValueError('D3D9On12 source context is missing or ambiguous: ' + name)
        value = value.replace(before, after)
    return value.encode('utf-8')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output', type=Path)
    parser.add_argument('--archive-cache', type=Path)
    parser.add_argument('--dependency-cache', type=Path)
    args = parser.parse_args(argv)
    from tools.graphics_lab import on12_product_patch, on12_runtime_build
    if set(EDITS) & set(on12_product_patch.EDITS):
        raise ValueError('The product patch now edits the same files; merge by hand.')
    on12_product_patch.EDITS = {**on12_product_patch.EDITS, **EDITS}  # this process only
    print(on12_runtime_build.build(args.output.resolve(), variant='product', archive_cache=args.archive_cache, dependency_cache=args.dependency_cache))
    return 0


if __name__ == '__main__':
    sys.exit(main())
