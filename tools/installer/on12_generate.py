"""Derive the On12 scene inputs from the player's own Gfx.bba.

Shipped as Launcher/On12/Generator/generate.py next to a copy of the shader
tools (tools/graphics_lab, tools/material_shaders, tools/lan) and run by
on12_pipeline.scene_inputs with ``python -I``:

    generate.py <Gfx.bba> <fresh output directory> <flavor>

Writes motion.bin and reactive.bin and prints one JSON line. Reads the archive
only; nothing derived from game data is part of the WePlay package.
"""
import hashlib
import json
from pathlib import Path
import sys


def main(argv):
    archive, output, flavor = Path(argv[1]), Path(argv[2]), argv[3]
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from tools.graphics_lab import on12_motion_scene, on12_reactive_sources
    with archive.open('rb') as stream:
        pin = hashlib.file_digest(stream, 'sha256').hexdigest()
    motion, motion_report, _ = on12_motion_scene.build(archive, pin, flavor, alpha_history=True, colour_motion=True)
    roles, roles_report = on12_reactive_sources.build(archive, pin, flavor, colour_motion=True, static_blend=True)
    if any(output.iterdir()):
        raise ValueError('Use a fresh output directory.')
    (output / 'motion.bin').write_bytes(motion)
    (output / 'reactive.bin').write_bytes(roles)
    print(json.dumps(dict(archive=pin, motion=motion_report['asset_sha256'], reactive=roles_report['asset_sha256'],
                          motion_pairs=motion_report['pairs'], reactive_pairs=roles_report['pairs'])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
