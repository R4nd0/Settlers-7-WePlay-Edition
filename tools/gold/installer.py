"""Gold-only offline installation and integrity contract. No History adapter."""
import argparse
import importlib.util
import json
from pathlib import Path, PurePosixPath
import shutil
import sys
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
spec = importlib.util.spec_from_file_location('gold_installer_prepare', Path(__file__).with_name('prepare.py'))
gold = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gold)

ADAPTER_SHA256 = '5ecdcf1f3c20ddf2088f342606bf0de77594e04820810e95ba15e72cabd2e840'
EXE_SHA256 = '76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab'
PYTHON_SHA256 = '90905e64a840557d8c1bc4f5b74db3d7ee85e3ffb217611cac1c7813acea4159'
FORMAT = 'weplay-gold-package-v1'
INSTALLED = 'weplay-gold-install-v1'
SOURCE_MENU_PINS = (# mixed menu of rc4.23-dev.3 (before the Map Forge rules reach the guests)
                    'f322e71a4cfd6ef6029c2c7b50904f16094449b98f2283a71153642236ca37e7',
                    'de8b63ab6934e2231a8279647414ec9c15422febc6a23d1aa8bb3485db657635',
                    '98cda030b82f94bcdb9ba8333ee8494831c3cf8ed8d26d9163d93060e5f76b92',
                    # mixed menu of the previous release (before the in-game lobby choice)
                    '6188cf2a999eabb93427fa1df236f01226b47a61d6d3bd3c29df5d6556006734',
                    # mixed menu of rc4.18-dev.7 (before the map choice on the Create page and the lobby kind labels)
                    '52d61facd0e755029465c8c58f56989d9fafcd85f52bf5a0e9a1007b385f7796',
                    # mixed menu of rc4.18-dev.9 (before rooms without a map and the room lock button)
                    'b9e69b5a60ea0aed4b13e02a2cc7e4c2ce916dc51fdea16ba93c5b7d63bd2955',
                    # mixed menu of rc4.18-dev.10 and dev.11 (before the status line panel and leaving a room without a restart)
                    '860eaa8446dd1b3dbc12de0049f6e08c5c8e40ef01bc3202ef5c7de150fb00bf',
                    # mixed menu of rc4.18-dev.13 (before guests bound into the open room and the room-end line)
                    'a8b8e65eae7953b56425f37e43ac40c2bc46354a0d24a04a6b6974d64a3417ae',
                    # mixed menu of rc4.18-dev.14 to dev.21 (before the world wait and the lobby status in the chat)
                    '41d720b7f8e61600fdd55b1de9b43a5d4e92f97b8ff553a9daf3fd3bb699298c',
                    # mixed menu of rc4.18-dev.22 and dev.23 (before a History guest's lobby used the multiplayer argument)
                    '332b400968acfdd1ba552b5ed13557c4205e8796315b560ae7b8b52a0d28f2c9',
                    # mixed menu of rc4.18-dev.24 (before the map flag and the closed seats' teams reached every guest)
                    'd578de78aa9fe81c4d297d4a6c94ca8949a088e3df2af6975aceb9106f535f9c',
                    # mixed menu of rc4.19 (before the lobby page followed an open room and the saves of a room)
                    '8feb99f4be4390d167d881041437cb8c44da4a9e4f9db348fb865c0996eda9fa',
                    # mixed menu of rc4.20-dev.1 (before the lobby page changed portrait textures and Gold left the browser page)
                    '7fd628ad9ae121e194f50931efc71500793d8a9c4be6724c7b69ed46c1db369a',
                    # mixed menu of rc4.20-dev.2 to rc4.23-dev.1 (before the lobby of a save showed the pictures of the computer players)
                    'f5dd344b49e6000f1647db7ff143329a519e7ec00f8ac3596286c39597b88c35')
SOURCE_STANDALONE_TOOLS = ('platform_standalone.py', 'isolated_process.py', 'standalone_entry.py',
                           'network_elevation.py', 'network_peer_policy.py')
ROOM_MENU_TOOLS = ('mixed_interface.py', 'mixed_main.lua', 'mixed_menu.lua', 'mixed_browser.lua',
                   'mixed_guest_browser.lua', 'mixed_guest_prepare.lua', 'mixed_guest_lobby.lua',
                   'mixed_saved_start.lua', 'mixed_room_menu.lua', 'room_ai_guest.lua', 'mixed_lobby_choice.lua',
                   'mixed_lobby_page.lua')
GOLD_ROOM_MENU_TOOLS = (*ROOM_MENU_TOOLS, 'neo_lobby.lua', 'neo_runtime_interface.py')
# Room menu tools a published base package may lack; the staged package must carry them.
ROOM_MENU_TOOLS_ADDED_LATER = ('mixed_lobby_choice.lua', 'mixed_lobby_page.lua')


def inventory(root, folders):
    result = {}
    for folder in folders:
        start = gold.plain(root / folder)
        if not start.is_dir():
            raise ValueError('Gold-Paket unvollständig: ' + folder)
        for path in start.rglob('*'):
            path = gold.plain(path)
            if path.is_file():
                name = path.relative_to(root).as_posix()
                if name.casefold() in {key.casefold() for key in result}:
                    raise ValueError('Mehrdeutiger Gold-Dateiname.')
                result[name] = gold.digest(path)
    return result


def read_json(path):
    path = gold.plain(path)
    if path.stat().st_size > 4 * 1024 * 1024:
        raise ValueError('Gold-Manifest zu groß.')
    return json.loads(path.read_text(encoding='utf8'))


def verified_files(root, files, folders):
    if not isinstance(files, dict) or not 1 <= len(files) <= 20000:
        raise ValueError('Ungültiges Gold-Dateimanifest.')
    for name, digest in files.items():
        if not isinstance(name, str):
            raise ValueError('Ungültiger Gold-Manifestpfad.')
        parts = PurePosixPath(name).parts
        if (not parts or parts[0] not in folders or '..' in parts or '\\' in name
                or ':' in name or name.startswith('/') or not isinstance(digest, str)
                or len(digest) != 64 or any(c not in '0123456789abcdef' for c in digest)):
            raise ValueError('Ungültiger Gold-Manifestpfad oder Fingerabdruck.')
        if gold.digest(root / name) != digest:
            raise ValueError('Gold-Datei fehlt oder wurde verändert: ' + name)


AI_PACK_TOOLS = tuple('ai-modding/' + name for name in (
    'ai_pack.py', 'ai-pack-pins.json', 'build_kingfredo.py', 'play_styles.py', 'fixed_layouts.py', 'weplay_ais.py', 'ais/__init__.py',
    'ais/queen_marry_x.py', 'ais/highpriest_fab.py', 'ais/lord_george_ii.py', 'ais/lady_ute.py', 'owner-settings.json',
    *(f'portraits/{slug}_portrait.png' for slug in
      ('kingfredo', 'queen_marry_x', 'highpriest_fab', 'lord_george_ii', 'lady_ute'))))
# Up to eight players and the new maps, the last step of the pack (tools/eight-players/eight_pack.py).
EIGHT_PLAYERS_TOOLS = tuple('eight-players/' + name for name in (
    'eight_pack.py', 'colour_icons.py', 'interface_patch.py', 'shr_patch.py', 'icon-places.json', 'texts.json')) + (
    'multiplayer-resume/interface_patch.py',) + tuple(  # its reader of the menu scripts; then the generator and its recipes
    'mapsmith/' + name for name in ('mapsmith.exe', 'LICENSES.txt', 'recipes/maps.json', *(f'recipes/WP_{name}.json' for name in (
        'Fifth_Crown', 'Sand_Harbour', 'Twin_Coast', 'Two_Mesas', 'Four_Volcanoes', 'Monastery_Ridge'))))
AI_PACK_TOOLS += EIGHT_PLAYERS_TOOLS


def ai_pack_digests():
    """(Interface.bba, Shr.bba, Videos3.bba) digests of a Gold copy with the WePlay AI pack, from the shipped pins."""
    pins = json.loads(gold.plain(Path(__file__).resolve().parents[1] / 'ai-modding/ai-pack-pins.json').read_text(encoding='utf-8'))
    edition = pins['editions']['gold']
    return tuple(next(iter(edition[kind].values())) for kind in ('interface', 'shr', 'videos'))


# AI pack sources a published base package may lack; the staged package must carry them.
AI_PACK_TOOLS_ADDED_LATER = ('ai-modding/owner-settings.json', 'ai-modding/play_styles.py', 'ai-modding/fixed_layouts.py', *EIGHT_PLAYERS_TOOLS)


def verify_package(app, *, source_package=False):
    app = gold.plain(app)
    value = read_json(app / 'package.json')
    if type(source_package) is not bool:raise ValueError('Invalid Gold source-package selection.')
    room=value.get('mixed_room',False)
    if type(room) is not bool or (room and value.get('platform_independent') is not True):
        raise ValueError('Ungültiges Gold-Raumpaket.')
    menu=gold.MIXED_MENU_SHA256 if room else gold.MENU_SHA256
    menus=(menu,*SOURCE_MENU_PINS) if source_package else (menu,)
    if (value.get('format') != FORMAT or value.get('menu_sha256') not in menus
            or type(value.get('platform_independent',False)) is not bool
            or value.get('multiplayer') is not False):
        raise ValueError('Unbekanntes Gold-Installationspaket.')
    verified_files(app, value.get('files'), ('Tools', 'Runtime', 'Payload', 'Definitions', 'Licenses'))
    if inventory(app, ('Tools', 'Runtime', 'Payload', 'Definitions', 'Licenses')) != value['files']:
        raise ValueError('Gold-Paketinventar verändert.')
    if type(value.get('weplay_ais',False)) is not bool or (value.get('weplay_ais',False) and (
            not room or any(('Tools/'+name) not in value['files'] for name in AI_PACK_TOOLS
                            if not (source_package and name in AI_PACK_TOOLS_ADDED_LATER)))):
        raise ValueError('Gold-KI-Paket unvollständig.')
    if room and (any(('Tools/gold/'+name) not in value['files'] for name in GOLD_ROOM_MENU_TOOLS
                     if not (source_package and name in ROOM_MENU_TOOLS_ADDED_LATER))
                 or 'Tools/neo-logistics/runtime.lua' not in value['files']):
        raise ValueError('Gold-Raummenü unvollständig.')
    adapters=(ADAPTER_SHA256,)
    if value.get('platform_independent',False):
        import platform_standalone
        adapters=platform_standalone.adapter_pins(gold=True) if source_package else (platform_standalone.GOLD,)
        platform_standalone.payload(app/'Payload/Platform',allow_legacy=source_package)
        tools=SOURCE_STANDALONE_TOOLS if source_package else (*platform_standalone.TOOLS,*platform_standalone.GOLD_SERVICE_TOOLS)
        if any(('Tools/gold/'+name) not in value['files'] for name in (*tools,'compatibility.py')):
            raise ValueError('Die Gold-Standalone-Werkzeuge fehlen.')
    for name, allowed in (
        ('Payload/weplay_gold_startup.dll', adapters),
        ('Payload/d3d9.dll', (gold.DXVK_SHA256,)), ('Definitions/Definitions.bin', (gold.DEFINITIONS_SHA256,))):
        if value['files'].get(name) not in allowed:
            raise ValueError('Gold-Paket enthält einen ungeprüften Laufzeitstand.')
    return value


def verify_game(app):
    app = gold.plain(app)
    return verify_root(app/'Game')


def verify_root(root):
    root = gold.plain(root)
    value = read_json(root / 'gold-install.json')
    if value.get('format') != INSTALLED or value.get('multiplayer') is not False:
        raise ValueError('Gold-Installation unvollständig.')
    if (root / 'PREPARATION-INCOMPLETE.txt').exists():
        raise ValueError('Gold-Vorbereitung unvollständig.')
    if type(value.get('network_runtime',False)) is not bool:raise ValueError('Gold-Installation unvollständig.')
    if value.get('network_runtime',False) and (value.get('platform_independent') is not True or
            any(name not in value.get('files',{}) for name in ('Runtime/python/python.exe','Runtime/dotnet/dotnet.exe',
                                                              'Runtime/easytier/easytier-core.exe'))):
        raise ValueError('Gold-Netzlaufzeit unvollständig.')
    folders=('Data','Launcher','Backup','Runtime') if value.get('network_runtime',False) else ('Data','Launcher','Backup')
    verified_files(root, value.get('files'), folders)
    adapter=ADAPTER_SHA256
    room=value.get('mixed_room',False)
    if type(room) is not bool or (room and value.get('platform_independent') is not True):
        raise ValueError('Ungültige Gold-Rauminstallation.')
    if value.get('platform_independent',False):
        import platform_standalone
        descriptor,_,binary=platform_standalone.load(root)
        adapter=descriptor['files'][binary.relative_to(root).as_posix()]
    menu, shared = (gold.MIXED_MENU_SHA256 if room else gold.MENU_SHA256), gold.SHARED_SHA256
    videos = gold.VIDEOS_SHA256
    if type(value.get('weplay_ais',False)) is not bool:raise ValueError('Ungültige Gold-Installation.')
    if value.get('weplay_ais',False):
        menu, shared, videos = ai_pack_digests()
    for name, expected in ((gold.EXE.as_posix(), EXE_SHA256),
                           (gold.INTERFACE.as_posix(), menu),
                           (gold.SHARED.as_posix(), shared),
                           (gold.VIDEOS.as_posix(), videos),
                           ('Launcher/weplay_gold_startup.dll', adapter),
                           (gold.EXE.with_name('d3d9.dll').as_posix(), gold.DXVK_SHA256)):
        if value['files'].get(name) != expected:
            raise ValueError('Gold-Installation hat einen ungeprüften Spielstand.')
    return value


def repair_inputs(root):
    root=gold.plain(root)
    report=read_json(root/'gold-development.json')
    files=report.get('source_files')
    if report.get('format')!='s7-gold-development-copy-v1' or not isinstance(files,dict) or not 1<=len(files)<=20000:
        raise ValueError('Gold repair inventory missing.')
    for name,hashed in files.items():
        parts=PurePosixPath(name).parts
        if (not parts or parts[0]!='Data' or '..' in parts or '\\' in name or ':' in name
                or not isinstance(hashed,str) or len(hashed)!=64 or any(c not in '0123456789abcdef' for c in hashed)):
            raise ValueError('Invalid Gold repair inventory.')
        gold.plain(root/name)
    import platform_standalone
    miles=gold.EXE.with_name('mss32.dll').as_posix()
    retained_miles=gold.plain(root/gold.EXE.with_name('weplay_miles_original.dll'))
    # Older Gold installers kept the original DLL at its original name.
    # An existing retained backup always wins and must pass its own hash guard.
    if not retained_miles.exists():retained_miles=gold.plain(root/miles)
    originals={gold.EXE.as_posix():gold.plain(root/'Backup/Settlers7R.original.exe').read_bytes(),
               gold.INTERFACE.as_posix():gold.plain(root/'Backup/Interface.original.bba').read_bytes(),
               miles:retained_miles.read_bytes()}
    shared_backup=gold.plain(root/'Backup/Shr.original.bba')
    if shared_backup.exists():originals[gold.SHARED.as_posix()]=shared_backup.read_bytes()
    else:originals[gold.SHARED.as_posix()]=gold.plain(root/gold.SHARED).read_bytes()
    if gold.sha256(originals[gold.SHARED.as_posix()])!=gold.SHARED_SOURCE_SHA256:
        raise ValueError('Gold retained shared archive changed.')
    # Copies made before the new maps have the original in place and no backup.
    videos_backup=gold.plain(root/'Backup/Videos3.original.bba')
    videos=videos_backup if videos_backup.exists() else gold.plain(root/gold.VIDEOS)
    originals[gold.VIDEOS.as_posix()]=videos.read_bytes()
    if gold.sha256(originals[gold.VIDEOS.as_posix()])!=gold.VIDEOS_SHA256:
        raise ValueError('Gold retained Videos3.bba changed.')
    for name,expected in ((gold.EXE.as_posix(),gold.GOLD_SHA256),(gold.INTERFACE.as_posix(),gold.INTERFACE_SHA256),(miles,platform_standalone.MILES_ORIGINAL)):
        if gold.sha256(originals[name])!=expected or files.get(name)!=expected:
            raise ValueError('Gold retained original changed.')
    return originals,files


def prepare_copy(app, source, target, *, managed=False, on_created=None, tracker=None, progress=None):
    """Prepare a new main-launcher instance, retaining originals for future repair."""
    app,source,target=map(gold.plain,(app,source,target))
    package=verify_package(app)
    if package.get('platform_independent') is not True: raise ValueError('platform_isolation_required')
    from bootstrap import ensure_closed
    ensure_closed(app)
    import platform_standalone
    platform_standalone.validate_location(target,gold=True)
    options={}
    if managed:
        originals,files=repair_inputs(source)
        options=dict(originals=originals,source_files=files)
    report=gold.prepare(source,target,definitions=app/'Definitions/Definitions.bin',dxvk=app/'Payload/d3d9.dll',
                        mixed_room=package.get('mixed_room',False),on_created=on_created,
                        tracker=tracker,progress=progress,
                        ai_pack=app/'Tools' if package.get('weplay_ais',False) else None,**options)
    (target/'Launcher').mkdir()
    shutil.copyfile(app/'Payload/weplay_gold_startup.dll',target/'Launcher/weplay_gold_startup.dll')
    platform_standalone.prepare(target,app/'Payload/Platform',gold=True,tracker=tracker)
    report.update(starter_created=True,shared_profile_isolated=True,offline_startup_adapter=True)
    (target/'gold-development.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    (target/'README.txt').write_text('WePlay Gold – Einzelspieler\nStart über den gemeinsamen WePlay-Starter.\n'
        'Spielstände und Einstellungen: LocalData/ProfileRoot/Profiles.\n'
        'Steam und Ubisoft Connect werden nicht benötigt.\n',encoding='utf-8')
    value={'format':INSTALLED,'files':inventory(target,('Data','Launcher','Backup')),'multiplayer':False,
           'platform_independent':True,'quiet_interface':True,'all_campaign_maps_selectable':True,
           'profile_isolation':'portable','source_files_verified':len(report['source_files'])}
    if package.get('mixed_room',False):value['mixed_room']=True
    if package.get('weplay_ais',False):value['weplay_ais']=True
    (target/'gold-install.json').write_text(json.dumps(value,indent=2)+'\n',encoding='utf-8')
    if tracker:
        for name,hashed in {**value['files'],**{n:gold.digest(target/n) for n in ('gold-install.json','gold-development.json','README.txt')}}.items():
            tracker(target/name,hashed)
    ensure_closed(app)
    return verify_root(target)


def install(app, source, *, emit=print):
    app = gold.plain(app)
    package=verify_package(app)
    # Never overwrite a loaded game/adapter or reuse an existing game directory.
    from bootstrap import ensure_closed
    ensure_closed(app)
    source = gold.source_root(source)
    target = gold.plain(app / 'Game')
    if package.get('platform_independent',False):
        import platform_standalone
        platform_standalone.validate_location(target,gold=True)
    if target.exists():
        raise ValueError('Die Gold-Spielkopie existiert bereits. Einen neuen Zielordner wählen.')
    if app.is_relative_to(source) or source.is_relative_to(app):
        raise ValueError('Gold-Quelle und Installationsziel müssen getrennt sein.')
    gold.inspect(source, app / 'Definitions/Definitions.bin')
    stage = app / ('GoldPreparation-' + uuid.uuid4().hex)
    emit('Gold wird kopiert und das bereinigte Interface vorbereitet ...')
    report = gold.prepare(source, stage, definitions=app / 'Definitions/Definitions.bin',
                          dxvk=app / 'Payload/d3d9.dll', mixed_room=package.get('mixed_room',False))
    launcher = stage / 'Launcher'
    launcher.mkdir()
    shutil.copy2(app / 'Payload/weplay_gold_startup.dll', launcher / 'weplay_gold_startup.dll')
    independent=package.get('platform_independent',False)
    if independent:
        import platform_standalone
        platform_standalone.prepare(stage,app/'Payload/Platform',gold=True)
    report.update(starter_created=True, shared_profile_isolated=True, offline_startup_adapter=True)
    (stage / 'gold-development.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    (stage / 'README.txt').write_text(
        'WePlay Gold – Einzelspieler\n\n'
        'Start über die WePlay-Gold-Verknüpfung im Startmenü.\n'
        'Bereinigtes Interface und vollständige Kampagnenauswahl sind installiert.\n'
        'Original-EXE und Original-Interface liegen unverändert in Backup.\n'
        + ('Spielstände/Einstellungen: innerhalb der Kopie unter LocalData/ProfileRoot/Profiles.\n'
           'Steam und Ubisoft Connect werden nicht benötigt; Windows-Netzisolation beim ersten Start bestätigen.\n'
           if independent else 'Spielstände: isoliertes Profil unter Documents/WePlay/Gold.\n'), encoding='utf8')
    files = inventory(stage, ('Data', 'Launcher', 'Backup'))
    value = {'format': INSTALLED, 'files': files, 'multiplayer': False,'platform_independent':independent,
             'quiet_interface': True, 'all_campaign_maps_selectable': True,
             'profile_isolation': 'portable' if independent else 'native-path-derived', 'source_files_verified': len(report['source_files'])}
    if package.get('mixed_room',False):value['mixed_room']=True
    (stage / 'gold-install.json').write_text(json.dumps(value, indent=2) + '\n', encoding='utf8')
    verify_root(stage)
    ensure_closed(app)
    stage.rename(target)
    emit('Gold bereit: bereinigtes Interface und vollständige Kampagnenauswahl.')
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--app', required=True, type=Path)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--quiet', action='store_true')
    args = parser.parse_args()
    try:
        install(args.app, args.source)
        return 0
    except (OSError, ValueError, RuntimeError) as error:
        if sys.stdout: print(str(error), flush=True)
        if sys.platform == 'win32' and not args.quiet and sys.stdout is None:
            import ctypes
            ctypes.windll.user32.MessageBoxW(None, str(error), 'WePlay Gold – Installation', 0x10)
        return 2


if __name__ == '__main__':
    raise SystemExit(main())
