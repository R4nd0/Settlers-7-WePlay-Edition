"""Private History Edition standalone export and relocation helper.

The export contains the owner's game files. Never publish it as a release asset.
The normal release App and its hash-checked Package are copied unchanged.
"""
import argparse
from contextlib import nullcontext
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import uuid

FORMAT = 'weplay-private-standalone-v1'
MANAGED_FORMAT = 'weplay-managed-standalone-v1'
RECORD = 'standalone.json'
PREFLIGHT_BUSY = 3


def modules(app):
    sys.path[:0] = [str(app / 'Package/Tools/installer')]
    import desktop_backend
    return desktop_backend


def descriptor(root):
    path = root / RECORD
    if path.stat().st_size > 4096:
        raise ValueError('Standalone-Manifest ist zu gross.')
    value = json.loads(path.read_text(encoding='utf-8'))
    if (not isinstance(value, dict) or set(value) != {'format', 'instance', 'package_id'}
            or value['format'] not in (FORMAT, MANAGED_FORMAT)
            or not isinstance(value['instance'], str)
            or not re.fullmatch('[0-9a-f]{32}', value['instance'])
            or not isinstance(value['package_id'], str)
            or not re.fullmatch('[0-9a-f]{64}', value['package_id'])):
        raise ValueError('Ungueltiges Standalone-Manifest.')
    return value


def accepted_executables(backend, manifest):
    return ((backend.install.EXPECTED_EXE, backend.install.STEAM_EXE)
            if manifest.get('steam_history', False) else (backend.install.EXPECTED_EXE,))


def relocated_ownership(backend, desktop, root, old_owner):
    marker=desktop.read(root/'desktop-owner.json')
    files=desktop.read(root/'desktop-files.json')
    owners=(old_owner,desktop.owner)
    if (marker not in ({'format':backend.FORMAT,'owner':owner,'instance':root.name} for owner in owners)
            or not isinstance(files,dict) or set(files)!={'format','owner','files'}
            or files['format']!=backend.FORMAT or files['owner'] not in owners
            or not isinstance(files['files'],dict) or len(files['files'])>30000):
        raise ValueError('Standalone-Verwaltung hat keine passende Besitzkennung.')
    for name,digest in files['files'].items():
        if (not isinstance(name,str) or not name or name.startswith('/') or '\\' in name or ':' in name
                or any(part in ('','.','..') for part in name.split('/')) or name.split('/')[0].casefold()=='localdata'
                or not isinstance(digest,str) or not re.fullmatch('[0-9a-f]{64}',digest)):
            raise ValueError('Ungueltiger Standalone-Dateistand.')
        backend.graphics._plain(root/name)
    return files


def recover_renderer_overlay(backend, desktop, game, package_id):
    """Retire only known renderer files after a pristine ZIP was overlaid.

    All game files must match the supplied baseline except the pinned DXVK
    DLL/config. Keep the old profile, caches and logs as a local backup. Saves,
    identity and preferences stay in place. A small journal makes interruption
    between profile rename and renderer removal recoverable.
    """
    graphics = backend.graphics
    baseline_raw = graphics._read(game / graphics.COMPAT, graphics.MAX_JSON)
    baseline = backend.content.validate(graphics._json(baseline_raw))
    if any(name.lower() in baseline['files'] for name in (graphics.DLL, graphics.CONF)):
        raise ValueError('Die Standalone-Sicherung enthaelt kein natives Grafik-Basismanifest.')
    owned = {graphics.DLL: graphics.DXVK_SHA256, graphics.CONF: graphics._hash(graphics.CONFIG)}
    for name, expected in owned.items():
        path = graphics._plain(game / name)
        if path.exists() and backend.content.digest(path) != expected:
            raise ValueError('Ein unbekanntes Grafikprofil wird nicht veraendert.')
    actual = backend.content.inventory(game)
    for name in owned:
        actual.pop(name.lower(), None)
    if actual != baseline['files']:
        raise ValueError('Die Spieldateien stimmen nicht mit der Standalone-Sicherung ueberein.')
    journal_path = game / 'standalone-renderer-recovery.json'
    journal = desktop.read(journal_path, limit=4096)
    folder = graphics._plain(game / graphics.STATE)
    if journal is None:
        if graphics._plain(folder / 'transaction.json').exists():
            raise ValueError('Eine laufende Grafiktransaktion muss zuerst abgeschlossen werden.')
        backup = folder.name + '-standalone-' + uuid.uuid4().hex
        journal = {'format': 'weplay-standalone-renderer-recovery-v1', 'package_id': package_id,
                   'baseline_sha256': graphics._hash(baseline_raw), 'backup': backup,
                   'had_profile': folder.exists()}
        desktop.write(journal_path, journal)
    if (set(journal) != {'format', 'package_id', 'baseline_sha256', 'backup', 'had_profile'}
            or journal['format'] != 'weplay-standalone-renderer-recovery-v1'
            or journal['package_id'] != package_id or journal['baseline_sha256'] != graphics._hash(baseline_raw)
            or type(journal['had_profile']) is not bool or not isinstance(journal['backup'], str)
            or not re.fullmatch(re.escape(folder.name) + '-standalone-[0-9a-f]{32}', journal['backup'])):
        raise ValueError('Die Standalone-Grafikwiederherstellung ist ungueltig.')
    backup = graphics._plain(folder.parent / journal['backup'])
    if journal['had_profile']:
        if folder.exists():
            if backup.exists():
                raise ValueError('Die Grafikprofilsicherung ist bereits belegt.')
            for path in folder.rglob('*'):
                graphics._plain(path)
            folder.rename(backup)
        if not backup.is_dir():
            raise ValueError('Die Grafikprofilsicherung fehlt.')
    for name, expected in owned.items():
        path = graphics._plain(game / name)
        if path.exists():
            if backend.content.digest(path) != expected:
                raise ValueError('Eine Grafikdatei wurde waehrend der Wiederherstellung veraendert.')
            path.unlink()
    backend.content.verify(game)
    graphics._plain(journal_path).unlink()


def bind(root, check_only=False):
    """Adopt only the one bundled instance; never follow an old absolute path."""
    backend = modules(root / 'App')
    root = backend.graphics._plain(root)
    desktop = backend.Desktop(root / 'App')
    # Setup runs this incoming script with the installed package's backend.
    # RC3.23 and earlier perform full checks directly and have no scoped cache.
    # The optional cache must not become a minimum-version requirement for an
    # upgrade; --check-only still calls package_id(full=True) and checks the
    # game copy's recorded file list (see check_game_preflight).
    verification = desktop.verification() if hasattr(desktop, 'verification') else nullcontext()
    with desktop.lock(), verification:
        if hasattr(desktop,'recover_publication'):desktop.recover_publication()
        value = descriptor(root)
        if value['format'] == MANAGED_FORMAT:
            # A deliberate move to shorter storage uses the already owned
            # installation. It is bound to this app and cannot be relocated
            # or re-adopted from a stale portable descriptor.
            installed = desktop.installed()
            if (installed is None or installed['container'] == str(desktop.app / 'Instances')
                    or installed['current'] != value['instance']
                    or installed['package_id'] != value['package_id']):
                raise ValueError('Standalone: missing or invalid managed storage.')
            return desktop
        game = backend.graphics._plain(desktop.app / 'Instances' / value['instance'])
        # Ordinary already-bound snapshots are display-only. Full verification
        # is retained below for adoption/relocation and at every game start.
        package_id = desktop.package_id()
        raw = desktop.read(desktop.state / 'installation.json')
        previous=[]
        repair_overlay = False
        # An already bound, valid launcher remains in charge of later updates.
        # Do not resurrect an old bundled instance after a managed game update.
        if raw is not None:
            # Never inspect an obsolete absolute container after relocation.
            installed=None
            if isinstance(raw,dict) and raw.get('container')==str(desktop.app/'Instances'):
                try:installed=desktop.installed()
                except (ValueError,OSError):pass
            if installed is not None:
                if installed['container'] != str(desktop.app / 'Instances'):
                    raise ValueError('Standalone verwendet einen externen Spielordner.')
                if installed['current'] != value['instance']:
                    return desktop
                # A launcher update can precede rebuilding the owned game.
                # Open its normal update/repair UI; do not repin or launch the
                # old game against the new package. Relocation still requires
                # the full adoption checks below when ownership is stale.
                if installed['package_id'] != package_id and value['package_id'] != package_id:
                    return desktop
                if installed['package_id'] == package_id:
                    if hasattr(desktop,'recover_launch_renderer'):desktop.recover_launch_renderer(game)
                    try:
                        backend.choice._renderer(game, {})
                    except PermissionError:
                        # Setup runs without administrator rights; the launcher that wrote this file had them.
                        # An unreadable file is no damage: the copy is bound already, so leave it as it is.
                        if check_only and not (game / 'standalone-renderer-recovery.json').exists():
                            return desktop
                        repair_overlay = True
                    except (OSError, ValueError):
                        repair_overlay = True
                    else:
                        if not (game / 'standalone-renderer-recovery.json').exists():
                            return desktop
            # A relocation can repair only this export's single managed copy.
            if (not isinstance(raw, dict)
                    or set(raw) != {'format', 'source', 'container', 'current', 'previous', 'package_id', 'renderer_policy'}
                    or raw['format'] != backend.INSTALL_FORMAT
                    or raw['current'] != value['instance'] or not isinstance(raw['previous'],list)
                    or len(raw['previous'])>16
                    or not isinstance(raw['package_id'], str)
                    or not re.fullmatch('[0-9a-f]{64}', raw['package_id'])):
                raise ValueError('Spielstand der Verwaltung passt nicht zum Export. Neu exportieren.')
            if (not isinstance(raw['container'],str) or not Path(raw['container']).is_absolute()
                    or Path(raw['container']).name!='Instances'):
                raise ValueError('Standalone verwendet einen externen Spielordner.')
            old_owner=hashlib.sha256(str(Path(raw['container']).parent).casefold().encode('utf-8')).hexdigest()
            seen={value['instance']}
            # Resolve only explicitly declared IDs below the new export.
            # Old file inventories are not repinned; changed/personal files
            # retain their existing protection during later cleanup.
            for item in raw['previous']:
                if (not isinstance(item,dict) or set(item)!={'container','instance'}
                        or item['container']!=raw['container'] or not isinstance(item['instance'],str)
                        or not re.fullmatch('[0-9a-f]{32}',item['instance']) or item['instance'] in seen):
                    raise ValueError('Standalone-Verlauf verweist auf einen externen oder ungueltigen Ordner.')
                seen.add(item['instance']);prior=backend.graphics._plain(game.parent/item['instance'])
                if not prior.exists():continue  # deleted by hand; the moved copy itself is checked below
                previous.append((prior,relocated_ownership(backend,desktop,prior,old_owner)))
        package_id = desktop.package_id(full=True)
        if package_id != value['package_id']:
            if (raw is None or raw['package_id']!=value['package_id']
                    or Path(raw['container'])==game.parent):
                raise ValueError('Standalone-Spiel und Launcher-Paket passen nicht zusammen.')
            # Rebind a moved installation using its existing, verified
            # ownership. Retain the old package ID to keep repair mandatory.
            files=relocated_ownership(backend,desktop,game,old_owner)
            backend.graphics.ensure_closed()
            with backend.graphics.session_lock(game):
                verified=backend.content.verify(game)['files']
                owned=files['files']
                expected_runtime={name:digest for name,digest in owned.items() if name.startswith('runtime/')}
                if (any(owned.get(name)!=digest for name,digest in verified.items())
                        or backend.content.inventory(game,('Runtime',))!=expected_runtime):
                    raise ValueError('Die verschobene Spielkopie stimmt nicht mit ihrer Verwaltung ueberein.')
                for instance,record in ((game,files),*previous):
                    desktop.write(instance/'desktop-files.json',{**record,'owner':desktop.owner})
                    desktop.write(instance/'desktop-owner.json',{
                        'format':backend.FORMAT,'owner':desktop.owner,'instance':instance.name})
                policy=raw['renderer_policy']
                modes=desktop.supported_renderers() if hasattr(desktop,'supported_renderers') else ('dxvk',)
                desktop.write(desktop.state/'installation.json',{**raw,'source':'','container':str(game.parent),
                    'previous':[{'container':str(game.parent),'instance':prior.name} for prior,_ in previous],
                    'renderer_policy':policy if policy in modes else 'dxvk'})
            return desktop
        if not game.is_dir():
            raise ValueError('Die mitgelieferte Spielkopie fehlt. Gesamten Standalone-Ordner kopieren.')
        backend.graphics.ensure_closed()
        package = desktop.read(desktop.package / 'package.json')
        baseline = backend.content.load(game / 'compatibility.json')
        backend.graphics._bundle(game, baseline)
        if backend.content.digest(game / 'Base/Bin/Settlers7R.exe') not in accepted_executables(backend, package):
            raise ValueError('Diese History Edition wird vom Standalone-Paket nicht unterstuetzt.')
        if hasattr(desktop,'recover_launch_renderer'):desktop.recover_launch_renderer(game)
        has_profile = (game / backend.graphics.STATE).exists()
        if has_profile and not repair_overlay:
            try:
                backend.choice._renderer(game, {})
            except (OSError, ValueError):
                repair_overlay = True
        if repair_overlay or (game / 'standalone-renderer-recovery.json').exists():
            with backend.graphics.session_lock(game):
                recover_renderer_overlay(backend, desktop, game, package_id)
        verified = backend.content.verify(game)
        expected = {'base/bin/uplay_r1_loader.dll': package['files']['payload/uplay_r1_loader.dll'],
                    'base/bba/interface.bba': package['patched_archive_sha256']}
        expected.update({name.removeprefix('payload/'): digest for name, digest in package['files'].items()
                         if name.startswith('payload/server/')})
        expected.update({'launcher/' + target.lower(): package['files']['tools/' + original.lower()]
                         for original, target in backend.install.launcher_sources(package)})
        if any(verified['files'].get(name) != digest for name, digest in expected.items()):
            raise ValueError('Die Spielkopie gehoert nicht zum mitgelieferten Release-Paket.')
        if backend.content.inventory(game, ('Runtime',)) != backend.content.inventory(desktop.package, ('Runtime',)):
            raise ValueError('Die mitgelieferte Spiellaufzeit ist beschaedigt.')
        # Renderer transactions acquire their own game lock.
        # An incoming preflight can still run with an older installed backend.
        # Current backends prepare DXVK without testing the physical GPU.
        probe = (desktop.cached_graphics_probe() if hasattr(desktop, 'cached_graphics_probe')
                 else desktop.probe(refresh=True))
        mode = desktop.renderer(game, 'dxvk', probe)
        with backend.graphics.session_lock(game):
            # Choose hardware on the destination, not the exporting PC.
            backend.choice.save_choice(game, desktop.default_choice(game, mode, probe))
            desktop.write(game / 'desktop-owner.json', {
                'format': backend.FORMAT, 'owner': desktop.owner, 'instance': value['instance']})
            # Renderer transactions publish their own verified content manifest.
            desktop.record_ownership(game)
            for prior,files in previous:
                desktop.write(prior/'desktop-files.json',{**files,'owner':desktop.owner})
                desktop.write(prior/'desktop-owner.json',{'format':backend.FORMAT,'owner':desktop.owner,'instance':prior.name})
            policy=raw.get('renderer_policy') if raw else 'dxvk'
            modes=desktop.supported_renderers() if hasattr(desktop,'supported_renderers') else ('dxvk',)
            desktop.write(desktop.state / 'installation.json', {
                'format': backend.INSTALL_FORMAT, 'source': '',
                'container': str(game.parent), 'current': value['instance'],
                'previous':[{'container':str(game.parent),'instance':prior.name} for prior,_ in previous],
                'package_id': package_id, 'renderer_policy': policy if policy in modes else 'dxvk'})
    return desktop


def build(app, source, output):
    backend = modules(app)
    app, source, output = map(backend.graphics._plain, (app, source, output))
    if output.exists() or not output.parent.is_dir():
        raise ValueError('Ein neuer Ausgabeordner in einem vorhandenen Ordner ist erforderlich.')
    for protected in (app, source):
        if output.is_relative_to(protected) or protected.is_relative_to(output):
            raise ValueError('Ausgabe muss getrennt von Spiel und Launcher liegen.')
    if (app / 'State').exists() or (app / 'Instances').exists():
        raise ValueError('Eine saubere Release-App ohne State/Instances verwenden.')
    manifest = backend.install.package_manifest(app / 'Package')
    base = backend.install.source_base(source, steam_supported=manifest.get('steam_history', False))
    executable = backend.content.digest(backend.content.member(base,'Bin/Settlers7R.exe'))
    if executable not in accepted_executables(backend, manifest):
        raise ValueError('Nur eine unterstuetzte History Edition kann exportiert werden.')
    edition = 'Steam' if executable == backend.install.STEAM_EXE else 'Ubisoft'
    # Validate paths before copying; no links and no existing user app state.
    for path in app.rglob('*'):
        backend.graphics._plain(path)
    required = sum(p.stat().st_size for p in app.rglob('*') if p.is_file())
    required += sum(p.stat().st_size for p in base.rglob('*') if p.is_file()) + 1024**3
    if shutil.disk_usage(output.parent).free < required:
        raise ValueError('Nicht genug freier Speicher fuer den Standalone-Export.')
    output.mkdir()
    incomplete = output / 'EXPORT-INCOMPLETE.txt'
    incomplete.write_text('Export noch nicht abgeschlossen. Nicht kopieren oder starten.\n', encoding='utf-8')
    print('Kopiere sauberen WePlay-Starter ...', flush=True)
    shutil.copytree(app, output / 'App')
    desktop = backend.Desktop(output / 'App')
    instance = uuid.uuid4().hex
    container = desktop.app / 'Instances'
    container.mkdir()
    game = container / instance
    backend.install.prepare(desktop.package, source, game, publish_starters=False)
    backend.content.verify(game)
    if (game / 'LocalData').exists():
        if not manifest.get('platform_independent',False):
            raise ValueError('Der frische Export darf keine lokalen Identitaeten enthalten.')
        allowed={'ProfileRoot','ProfileRoot/THE SETTLERS 7 - History Edition'}
        for path in (game/'LocalData').rglob('*'):
            backend.graphics._plain(path)
            if not path.is_dir() or path.relative_to(game/'LocalData').as_posix() not in allowed:
                raise ValueError('Der frische Standalone-Export enthält bereits persönliche Daten.')
    # No absolute source path, machine settings, accounts, rooms or identities.
    (output / RECORD).write_text(json.dumps({
        'format': FORMAT, 'instance': instance, 'package_id': desktop.package_id(full=True)}, indent=2) + '\n', encoding='utf-8')
    shutil.copyfile(Path(__file__), output / 'standalone.py')
    starter = ('@echo off\r\nsetlocal\r\n'
               '"%~dp0App\\Package\\Runtime\\python\\python.exe" -B "%~dp0standalone.py" '
               '--root "%~dp0."\r\nif errorlevel 1 pause\r\n')
    (output / 'WePlay-Starten.cmd').write_bytes(starter.encode('ascii'))
    (output / 'LIESMICH.txt').write_text(
        'WePlay - privater ' + edition + '-Standalone-Export\n\n'
        'Den GESAMTEN Ordner auf den anderen Windows-PC kopieren oder dort entpacken.\n'
        'In einen beschreibbaren lokalen Ordner legen, z.B. D:\\Spiele\\WePlay.\n'
        'App\\S7Launcher.exe oder WePlay-Starten.cmd starten. Beim ersten Start werden Dateien geprueft und\n'
        'Grafikkarte/Bildschirm auf diesem PC neu ausgewaehlt. Das kann dauern.\n'
        'Danach im normalen WePlay-Starter Namen eingeben und Spielmodus waehlen.\n'
        'Uplay/Ubisoft Connect und eine zweite Installation werden fuer diese\n'
        'vorbereitete Kopie nicht vom lokalen Adapter geladen.\n'
        + ('Steam und Ubisoft Connect werden fuer diese Kopie nicht benoetigt. Windows-Netzisolation beim ersten Start bestaetigen.\n'
           'Spielstaende und Einstellungen liegen innerhalb der Kopie unter LocalData/ProfileRoot.\n'
           if manifest.get('platform_independent',False) else
           ('Bei der Steam-Version Steam geoeffnet lassen; die normale Steam-Spielpruefung bleibt aktiv.\n' if edition == 'Steam' else '')) +
        'Python und .NET sind dabei; fuer LAN/Internet ggf. Windows-Freigabe bestaetigen.\n'
        'Windows 10 x64 ab Build 19045 oder Windows 11 erforderlich.\n\n'
        'Dies ist eine frische Kopie ohne deine Spielstaende, Konten, Discord-Verbindung\n'
        'oder lokalen Spielerkennungen. Jeden PC aus diesem unveraenderten Export\n'
        'einrichten, bevor darauf gespielt wird. Nicht laufend verschieben/kopieren.\n'
        'Die Originalinstallation bleibt unveraendert. Enthaltene Spieldateien\n'
        'sind eine private Sicherung; diesen Ordner nicht oeffentlich hochladen.\n\n'
        'Updates und Reparaturen verwenden diese WePlay-Kopie und ihre lokalen Reparaturdaten.\n'
        'Die Originalinstallation wird nach erfolgreicher Vorbereitung nicht mehr benoetigt.\n'
        'Pruefung auf diesem PC ist kein Startnachweis auf deinem anderen PC\n'
        'und keine Garantie fuer desyncfreie Mehrspielerpartien.\n', encoding='utf-8')
    incomplete.unlink()
    print('Standalone-Export fertig: ' + str(output), flush=True)
    return output


EMPTY_SHA256=hashlib.sha256(b'').hexdigest()
GAME_ROOTS=('Base','Server','Launcher')


def listed_copy_matches(backend,game,recorded=None):
    """Compare the game copy with its recorded file list without reading ~7 GB.

    Owner decision 2026-12-07: re-hashing the whole copy before every launcher
    update took 70-95 s on a hard disk with nothing else to show for it. The
    play path still verifies every byte before each start; here we only refuse
    missing, extra, linked, ambiguous or emptied files.
    """
    roots=getattr(backend.content,'ROOTS',GAME_ROOTS)
    if recorded is None:expected=backend.content.load(game/'compatibility.json')['files']
    else:
        # Same files and digests, plus the launcher's own metadata and runtime.
        top={name.lower() for name in roots}
        expected={name:digest for name,digest in recorded.items() if name.split('/')[0] in top}
    game=Path(os.path.abspath(game))
    seen=set()
    for directory in roots:
        stack=[game/directory]
        info=os.lstat(stack[0])
        if not os.path.isdir(stack[0]) or getattr(info,'st_file_attributes',0)&0x400 or os.path.islink(stack[0]):
            return False
        while stack:
            with os.scandir(stack.pop()) as entries:
                for entry in entries:
                    info=entry.stat(follow_symlinks=False)
                    if entry.is_symlink() or getattr(info,'st_file_attributes',0)&0x400:return False
                    if entry.is_dir(follow_symlinks=False):
                        stack.append(Path(entry.path));continue
                    if not entry.is_file(follow_symlinks=False):return False
                    key=Path(entry.path).relative_to(game).as_posix().lower()
                    if key in seen or key not in expected:return False
                    if info.st_size==0 and expected[key]!=EMPTY_SHA256:return False
                    seen.add(key)
    return seen==set(expected)


def launcher_file_list(backend,desktop,game):
    """The launcher's list of this copy, for a compatibility.json only administrators may read.

    Launchers up to rc4.18-dev.24 run as administrator and left that file with administrators-only rights
    (graphics_profile._scratch), while Setup runs without them.
    """
    value=desktop.read(game/'desktop-files.json')
    files=value.get('files') if isinstance(value,dict) else None
    if (not isinstance(files,dict) or value.get('format')!=backend.FORMAT or value.get('owner')!=desktop.owner
            or not all(isinstance(name,str) and isinstance(digest,str) and re.fullmatch('[0-9a-f]{64}',digest)
                       for name,digest in files.items())):
        raise ValueError('Die Dateiliste des Launchers fehlt oder passt nicht zur Spielkopie.')
    return files


def check_game_preflight(backend,desktop):
    desktop.package_id(full=True)
    game=desktop.game()
    try:
        try:matches=listed_copy_matches(backend,game)
        except PermissionError:
            matches=listed_copy_matches(backend,game,launcher_file_list(backend,desktop,game))
        if not matches:
            raise ValueError('Die Dateiliste der Spielkopie weicht ab.')
    except (OSError,ValueError):
        if not hasattr(backend,'install'):
            raise
        # Existing standalone instances may have rebuildable changed files.
        # Verify all retained assets and stock repair inputs before replacing
        # the launcher; the actual play path still verifies the full copy.
        backend.content.load(game/'compatibility.json')
        package=desktop.package_manifest()
        files,originals=backend.install.repair_source(game,steam_supported=package.get('steam_history',False),
                                                      tools=desktop.package/'Tools')
        for name,digest in files.items():
            if name not in originals and backend.content.digest(backend.content.member(game,name))!=digest:
                raise ValueError('Unveraenderte Spieldatei fehlt oder ist beschaedigt: '+name)
        print('Die Spielkopie kann aus geprueften Reparaturdaten wiederhergestellt werden.',flush=True)
    else:
        print('Standalone-Spielkopie und Starter sind gueltig.',flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path)
    parser.add_argument('--check-only', action='store_true')
    parser.add_argument('--build', action='store_true')
    parser.add_argument('--app', type=Path)
    parser.add_argument('--source', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    try:
        if args.build:
            if not all((args.app, args.source, args.output)):
                parser.error('--build requires --app, --source and --output')
            build(args.app, args.source, args.output)
        else:
            root = (args.root or Path(__file__).parent).absolute()
            if (root / 'EXPORT-INCOMPLETE.txt').exists():
                raise ValueError('Standalone-Export ist nicht abgeschlossen.')
            print('Pruefe Standalone-Verwaltung ...', flush=True)
            desktop = bind(root, args.check_only)
            if args.check_only:
                check_game_preflight(modules(desktop.app),desktop)
            else:
                environment = {key: value for key, value in os.environ.items()
                               if not key.upper().startswith(('DOTNET_', 'CORECLR_', 'COR_', 'COMPLUS_'))}
                return subprocess.call([str(desktop.app / 'DesktopRuntime/dotnet.exe'),
                                        str(desktop.app / 'S7Launcher.dll')], cwd=desktop.app, env=environment)
        return 0
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        print('Standalone abgebrochen: ' + str(exc), flush=True)
        if args.check_only and not args.build and str(exc)=='operation_busy':
            return PREFLIGHT_BUSY
        return 2


if __name__ == '__main__':
    raise SystemExit(main())
