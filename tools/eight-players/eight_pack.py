"""Last archive step of a prepared copy: up to eight players and the new maps.

Runs inside the WePlay AI pack (tools/ai-modding/ai_pack.py), after every other change of Interface.bba and Shr.bba,
in all three editions. Everything is made from the player's own files:

    Interface.bba   lobbies, loading screen, ranking, statistics ... for up to eight; second map list in the menus
    Shr.bba         player colours 8 and 9 (orange, white), texts of the filters and maps
    Videos3.bba     the new maps (WIPMaps/Skirmish/...) and the icons in the two new colours

Videos3.bba is used because it is small, equal in all editions and searched by the game; its videos stay as they are.
"""
import json
import mmap
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'lan')]
from bba import Archive
import colour_icons
import interface_patch
import shr_patch

CATALOGUE = HERE.parent / 'mapsmith/recipes/maps.json'
BUILDER = HERE.parent / 'mapsmith/mapsmith.exe'
MAPS = 'Maps/Skirmish/'
NEW_MAPS = 'WIPMaps/Skirmish/'
ORIGINAL_NAMES = {'gfx.bba', 'maps.bba', 'videos3.bba'}


class BuilderBlocked(ValueError):
    """Windows did not start the generator, as after an antivirus detection; the launcher knows the code."""
    code = 'map_builder_blocked'


def catalogue():
    return json.loads(CATALOGUE.read_text(encoding='utf-8'))['maps'] if CATALOGUE.is_file() else []


def texts():
    result = shr_patch.load_texts()
    for entry in catalogue():
        result[entry['folder']] = entry['title']
        result['WIPMaps\\Skirmish\\' + entry['folder']] = entry['title']  # save list, journal and final report ask by path
        result[entry['folder'] + '_MapDescription'] = entry['description']
    return result


class Mapped:
    """A large archive read through the page cache instead of a copy in memory."""

    def __init__(self, path):
        self.stream = open(path, 'rb')
        self.view = mmap.mmap(self.stream.fileno(), 0, access=mmap.ACCESS_READ)
        self.archive = Archive(self.view, copy=False)

    def __enter__(self):
        return self.archive

    def __exit__(self, *_):
        self.archive = None
        self.view.close()
        self.stream.close()


def icons(gfx):
    with Mapped(gfx) as archive:
        return colour_icons.build(lambda name: archive.read(f'Graphics/Textures/GUI/{name}.png'))


def build_maps(maps, work):
    """{archive member: bytes} of all new maps; the builder checks each result against its recipe."""
    work, files = Path(work), {}
    entries = catalogue()
    recipes = {entry['folder']: CATALOGUE.parent / entry['recipe'] for entry in entries}
    sources = {name for recipe in recipes.values() for name in json.loads(recipe.read_text(encoding='utf-8'))['sources']}
    with Mapped(maps) as archive:
        for name, entry in archive.entries.items():
            if entry.values[4] != 256 and name.startswith(MAPS) and name[len(MAPS):].split('/')[0] in sources:  # 256: a folder
                target = work / 'sources' / name[len(MAPS):]
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(archive.read(name))
    for folder, recipe in recipes.items():
        out = work / 'maps' / folder
        out.parent.mkdir(exist_ok=True)
        try:
            done = subprocess.run([str(BUILDER), 'build', str(recipe), str(work / 'sources'), str(out)], capture_output=True,
                                  text=True, timeout=600, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        except OSError as error:
            raise BuilderBlocked('map_builder_blocked') from error
        if done.returncode:
            raise ValueError(f'map_not_built: {folder}')
        files.update({f'{NEW_MAPS}{folder}/{file.name}': file.read_bytes() for file in sorted(out.iterdir())})
        shutil.rmtree(out)
    return files


def build(folder, shr, interface):
    """New (Shr.bba, Interface.bba, Videos3.bba) for a copy whose archives lie in folder; writes nothing there."""
    names = {path.name.lower(): path for path in Path(folder).iterdir()}
    if ORIGINAL_NAMES - names.keys():
        raise ValueError('eight_players_archive_missing')
    sheet, table = icons(names['gfx.bba'])
    added = {colour_icons.TEXTURE: sheet}
    if catalogue():
        with tempfile.TemporaryDirectory(prefix='weplay-maps-') as work:
            added.update(build_maps(names['maps.bba'], work))
    videos = Archive(names['videos3.bba'].read_bytes()).add(added)
    return shr_patch.build(shr, texts()), interface_patch.build(interface, table), videos
