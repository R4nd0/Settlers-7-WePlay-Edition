"""Strict shared catalog; only independently approved catalogs admit a launch."""
from dataclasses import dataclass, field
import hashlib
import json
from pathlib import Path
import re
import stat

import compatibility
import crossplay_session

FORMAT = 'weplay-crossplay-content-v1'
MAX_BYTES = 16 * 1024 * 1024
MAX_FILES = 30000
# Exact official-input inventory with the independently built room adapters
# and reproducible mixed menus. The RC4 signer separately requires installed
# gameplay receipts for this exact package and every host edition.
APPROVED_DIGESTS = frozenset({
    # Map Forge rules reach the guests of a room. Approved by the owner in chat on 2027-01-01 for rc4.23-dev.4.
    '88427c056c4abd4328c44c9a9a5128c5b9a475c09afc92abe055f91c2f9bdf39',
    # Campaign boards with spare trade places open again (issue 5). Approved by the owner in chat on 2027-01-01 for rc4.23-dev.3.
    '200d2aa1d98077b9ce3ef4f3837c3ec56a55eeb3491e506e634b4ae46560e53b',
    # One-click WePlay Online entries in the History and Gold main menus with the tuned WePlay AIs
    # (f603348). Approved by the owner in chat on 2026-12-11; replaces 9b5f1126...
    '0665d3823c8825b252f93a4f2bfdc439d6220b196cb7772b4f50f2e725560e8a',
    # Map choice on the in-game Create page, LAN and public games in one lobby list, simplified launcher
    # (rc4.18-dev.8). Approved by the owner in chat on 2026-12-11.
    '993754da5d05046364c2c9c888f7a2c99510f3c1771aa035e7c11ae27158c3ba',
    '4ef33244ee5a6ed86c37f26b4629a3477c6aeeeb511ca81e59d897b52cdfb6b8',
    # Same input inventory with the verified History board recovery patch.
    '2e3e58624335713d7011914c89c167fdacae492784aa4ca16e18049d83e4e85a',
    # History board recovery using the synchronous coroutine guard.
    'e92606587a4be9d711ffa882cc460af010c7afd9c5bcf7cb08c6cf18469076ee',
    # The previous catalog with the WePlay AI pack archives (docs/WEPLAY-AIS-RELEASE.md);
    # three-edition crossplay with AI players, approved by the owner 2026-12-04.
    '47599391ecb48a8448470059089dbaa222fba918a452617e21b5b1a91520bb83',
    # The same catalog after the History menu patch that records an open start slot
    # as closed and warns once per game about a failed autosave (rc4.17-dev.2).
    # Verified in a public EasyTier lobby (History host and guest) and in the
    # three-edition crossplay acceptance with each edition as host (2026-12-06).
    '4cac4a379dc44c02e3096142886a90819a8362c287ee7c9017cbca1857f5cb50',
    # The same catalog with the tuned WePlay AI pack (rc4.18-dev.1: new strategies and
    # lobby texts, Gold and History Interface.bba and Shr.bba rows). Admitted for
    # rc4.18-dev.1 before the crossplay run; verified for rc4.18-dev.2 (2026-12-07) in
    # the three-edition acceptance against a WePlay AI with each edition as host
    # (save, reload in a new room, continued play without CRC mismatch).
    'aa6b0e18d1b3722326e5f7e8be34549e10d20857a2c4ccc2d3bfe31a2f89f3c4',
    # The same catalog with open-seat room binding (History and Gold late bind in
    # the game, the room broker and the Gold adapter ad7f6aa5). Digest approved by the
    # owner in chat on 2026-12-11; the three-edition acceptance follows.
    '47e12600f09868ea98383499380b1f43f4730bc2fe8d458e424f2cca47168935',
    # Open rooms for any map: the host's room lock, guests bind at the lock, Gold host closed seats
    # (adapters History 8befaa79, Gold 92394bd6). Digest approved by the owner in chat on 2026-12-15;
    # the three-edition acceptance follows.
    '2fc764733cde43f6a272895bc7e7b0a66f5e1ab9b411330a1347c0cd452d0b08',
    # WePlay Online without windows in between, the next lobby without a restart, the host lands on the map screen
    # (rc4.18-dev.13: menu scripts of stage 2 and of the re-bind in all three Interface.bba; adapters History 5919e394,
    # Gold f00ded53). Approved by the owner in chat on 2026-12-16.
    '5e517e89c132073de8030c10e659f4758858831d6933b911301ca240efbc71ef',
    # WePlay Online panel after the dead-end review of rc4.18-dev.13 (the Restart button, the panel closed before the menu rebuild, German umlauts; commit a1d6a5b). Same adapters.
    # Approved by the owner in chat on 2026-12-17.
    '48cbbf7d11df07533a6e3521db40f4d1f68329c923964a7607307a6090161243',
    # Room menu: the room leave reads its kept map originals raw (the game's locked global table) and the room
    # kernel drops itself after the leave, so the same game takes a second lobby without a restart (commit
    # 6895a0f; chain lab dev13d-batch-2, dev13d-rebind-probe-1). Same adapters.
    # Approved by the owner in chat on 2026-12-17.
    '2f5a9d8e8e5e3cbe2a251efe9bf0263fe762c5811f742e65631a4f5b7d98b673',
    # Room join: guests bound into the host's lobby before START, the room end as a lobby line and the room broker
    # shrunk to the map's seats (commits 114da4e..073bcc5; menu archives History 5232a87f, Gold 63aa6565; chain lab
    # join-full-3/4 over EasyTier). Same adapters. Approved by the owner in chat on 2026-12-19.
    'af4440d92690284377ad6557c0e44005ebf38644369ab5ebfbc2cc0d891c5910',
    # The game creates its world once the room's map is loaded (simple-menu loading screen hang), the simple menu
    # as default, the quiet History banner without Quickstart, no INVITE and the lobby status in the chat (commits
    # 3fd6b7a..91514dc; menu archives History 10d21e07, Gold c0cb8167). Same adapters.
    # Approved by the owner in chat on 2026-12-21.
    '2e12d383c9024ea16b268adad47ae083f8e8a8ef70a66b59fc775b6b20516c44',
    # A History guest creates its lobby with the original multiplayer argument, not the map's seat count (commit
    # 5672889; menu archives History 258b17cb, Gold 3e00bc9b; two-copy lab real-1, swap-1).
    # Approved by the owner in chat on 2026-12-21.
    'afef9bc37db1ba92c376e23ba18e21590b235ba12755c53cd1e009ed60459f4a',
    # Every guest gets the map's own setup flags and the teams of closed seats, and the LAN start keeps the game's
    # own multiplayer entry (commits 16562c4, ab6199b, 6a2e4f0; menu archives History 22aa4f01, Gold cff54898;
    # one-PC lab s4 and s5). Approved by the owner in chat on 2026-12-22.
    '1a58f511417c8130d702d5e032170c0b80db3dc9bc075f0c87de6cc5fcbe868e',
    # The lobby pages follow an open room and its options, a room can offer a multiplayer save (commit 0d4a8bd; menu
    # archives History 7644ccec, Gold 94c81286; one-PC lab r5). Approved by the owner in chat on 2026-12-22.
    '767eb8594a83d3d606d9305a179d44a1417c5e79632142dbb60ebe5164472c39',
    # The lobby of a multiplayer save names the seats and what is missing, and the lobby and list pages say more (commits
    # b9cedda, eb4e8f6; menu archives History ed284d24, Gold 40ae1cc0; one-PC lab r15, r16). Approved by the owner in
    # chat on 2026-12-24.
    '3a718288966d7e972af7ea7bf33a889cd83bf1b199076a373670dc9eb39996ff',
    # The same files with NEO feature mask 51 instead of 19: the scarce goods rule (NEO7) for all three editions. Part of the
    # Development release with NEO7 that the owner approved in chat on 2026-12-30.
    '0cac0057b4c0a69d07985f6146e30fa9c213a728e26005e9d95a9ce9b00bfd8c',
    # The same files with NEO feature mask 115 instead of 51: transport bookings whose order is gone sort alike in Gold and
    # History. Approved by the owner in chat on 2026-12-31 for the next Development release.
    '7267ec7c9927e56197da2989a438fd9ca942b526eb1e2b0fd86bd5ab18a66642',
    # Menus and texts for up to eight seats, six new maps in Videos3.bba, play styles and fixed layouts of the WePlay AIs (AI pack
    # c22ed7a3; History de74c287, fa579b68; Gold e7a7c435, af02b09f; both 8c1251c5). Approved by the owner in chat on 2026-12-31
    # for rc4.23-dev.2.
    '525e56ce5fcc6e31e5bf31a323e27e08f22b32cd928558fedfb27aaf884a5d58',
})
PACKAGE_CATALOG = 'Payload/Crossplay/catalog.json'
# NEO rules of a mixed room (native/crossplay_neo_selection.h). A new rule changes the catalog digest, so versions with
# other rules do not get into each other's rooms.
NEO_FEATURES = 115
REQUIRED = {
    1: ('Data/Base/_Dbg/Bin/Release/Settlers7R.exe', 'Launcher/weplay_gold_startup.dll'),
    2: ('Base/Bin/Settlers7R.exe', 'Base/Bin/uplay_r1_loader.dll'),
    3: ('Base/Bin/Settlers7R.exe', 'Base/Bin/uplay_r1_loader.dll'),
}
GAME_SCOPE = {1:'Data',2:'Base',3:'Base'}
PRIVATE_COMPONENTS = frozenset(('localdata', 'profile', 'profiles', 'savegames', 'saves',
                               'account', 'accounts', 'backup', 'backups', 'cache', 'caches', '.agent', '.git'))


def unused_by_game(name):
    """Files S7 never loads: the runtime setups of the store and the printed manuals. A room does not depend on them."""
    name = name.casefold()
    return name in compatibility.NETWORK_AUXILIARIES or name.startswith('base/bin/manuals/')


def file_id(value):
    if (not isinstance(value, str) or not 1 <= len(value) <= 240 or value.startswith('/')
            or any(not 32 <= ord(c) <= 126 or c in '\\:*?"<>|' for c in value)):
        raise ValueError('crossplay_catalog_invalid')
    for part in value.split('/'):
        if (not part or part in ('.', '..') or part.endswith(('.', ' '))
                or part.casefold() in PRIVATE_COMPONENTS
                or re.fullmatch(r'(?i:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\..*)?', part)):
            raise ValueError('crossplay_catalog_invalid')
    return value


def unique(items):
    result = {}
    for key, value in items:
        if key in result: raise ValueError('crossplay_catalog_invalid')
        result[key] = value
    return result


def plain_asset(path):
    """Reject every reparse component before resolving or traversing it."""
    path=Path(path).absolute()
    for part in (path,*path.parents):
        info=part.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info,'st_file_attributes',0)&0x400:
            raise ValueError('crossplay_content_changed')
    return compatibility.plain(path)


_RENDERER_PINS = {}
ON12_JOURNAL = 'LocalData/on12-renderer.json'


def allow_running_renderer(pins):
    """Name the On12 renderer files (relative to the game's Bin folder) a running game may carry.

    A late join verifies the copy while the game runs. An On12 start deploys dxwrapper, d3d9on12 and its ini
    beside the game and swaps d3d9.dll (on12_pipeline.apply_renderer); they are pinned renderer files and do not
    touch the simulation. {name: digests} or None for strict verification (rc4.18-dev.10 refused every
    in-game "Create lobby" with crossplay_content_changed on an On12 start)."""
    global _RENDERER_PINS
    _RENDERER_PINS = {name.casefold(): frozenset(pins_) for name, pins_ in (pins or {}).items()}


LAUNCH_JOURNAL = 'LocalData/d3d9-launch.json'  # graphics_profile.RENDERER_JOURNAL
ABSENT = 'absent'  # a running native-renderer game has no game-local d3d9.dll (graphics_profile.apply_launch_renderer)


def launch_renderer(root):
    """{relative casefolded d3d9 name: digests} while this copy's launch journal shows a swapped renderer, else {}.

    A native start removes the game-local d3d9.dll and an async start replaces it with the pinned async DXVK for the
    session (graphics_profile.apply_launch_renderer, journal LocalData/d3d9-launch.json); the exit restores the
    catalog file. A late join verifies the copy while the game runs, so without this every native or async player
    failed with crossplay_content_changed (chain lab dev13f-dcb6425-2, 2026-12-17). Renderer only, no simulation."""
    journal = Path(root) / LAUNCH_JOURNAL
    if not journal.is_file():
        return {}
    import graphics_profile as graphics
    try:
        record = json.loads(journal.read_bytes()[:256].decode('utf-8'))
    except (OSError, ValueError, UnicodeError):
        return {}
    mode = record.get('renderer') if isinstance(record, dict) and set(record) == {'renderer'} else None
    if mode == 'native':
        allowed = frozenset({ABSENT})
    elif mode in graphics.ASYNC_RENDERERS:
        allowed = frozenset({graphics.ASYNC_RENDERERS[mode]})
    else:
        return {}
    import platform_standalone
    _, executable, _ = platform_standalone.load(root)
    return {Path(executable).with_name('d3d9.dll').relative_to(root).as_posix().casefold(): allowed}


def running_renderer(root):
    """{relative casefolded name: digests} of the renderer a running game carries (On12 journal or launch journal)."""
    result = launch_renderer(root)
    if not _RENDERER_PINS:
        return result
    journal = Path(root) / ON12_JOURNAL
    if not journal.is_file():
        return result
    import platform_standalone
    _, executable, _ = platform_standalone.load(root)
    folder = Path(executable).parent.relative_to(root).as_posix()
    result.update({(folder + '/' + name).casefold(): pins for name, pins in _RENDERER_PINS.items()})
    return result


def asset_names(root,edition):
    """Enumerate the full game scope without reading any file contents.

    There are no suffix exclusions. Writable logs/caches belong outside assets;
    unknown private directories are rejected before they are traversed.
    """
    start=plain_asset(root/GAME_SCOPE[edition])
    if not start.is_dir():raise ValueError('crossplay_content_changed')
    pending=[start];seen=set();files=set()
    while pending:
        folder=plain_asset(pending.pop())
        for child in folder.iterdir():
            path=plain_asset(child)
            name=file_id(path.relative_to(root).as_posix()).casefold()
            if name in seen or len(seen)>=MAX_FILES*2:raise ValueError('crossplay_content_changed')
            seen.add(name)
            if path.is_dir():pending.append(path)
            elif path.is_file():files.add(name)
            else:raise ValueError('crossplay_content_changed')
            if len(files)>MAX_FILES:raise ValueError('crossplay_content_changed')
    return files


@dataclass(frozen=True)
class Catalog:
    canonical: bytes = field(repr=False)
    digest: bytes = field(init=False)
    profiles: tuple = field(init=False, repr=False)

    def __post_init__(self):
        if type(self.canonical) is not bytes or not 1 <= len(self.canonical) <= MAX_BYTES:
            raise ValueError('crossplay_catalog_invalid')
        try:
            data = json.loads(self.canonical.decode('utf-8'), object_pairs_hook=unique)
            if (not isinstance(data, dict) or set(data) != {'format', 'native_protocol', 'neo_features', 'editions'}
                    or data['format'] != FORMAT or type(data['native_protocol']) is not int
                    or data['native_protocol'] != 1 or type(data['neo_features']) is not int
                    or data['neo_features'] != NEO_FEATURES or not isinstance(data['editions'], list)
                    or len(data['editions']) != 3):
                raise ValueError('crossplay_catalog_invalid')
            profiles = []
            for edition, profile in enumerate(data['editions'], 1):
                if (not isinstance(profile, dict) or set(profile) != {'edition', 'files'}
                        or type(profile['edition']) is not int or profile['edition'] != edition
                        or not isinstance(profile['files'], list) or not 1 <= len(profile['files']) <= MAX_FILES):
                    raise ValueError('crossplay_catalog_invalid')
                records, seen, previous = [], set(), ''
                for row in profile['files']:
                    if not isinstance(row, dict) or set(row) != {'id', 'sha256'}:
                        raise ValueError('crossplay_catalog_invalid')
                    name = file_id(row['id']); digest = row['sha256']
                    in_scope=name.casefold().startswith(GAME_SCOPE[edition].casefold()+'/')
                    if ((not in_scope and name!=REQUIRED[edition][1])
                            or name <= previous or name.casefold() in seen or not isinstance(digest, str)
                            or not re.fullmatch('[0-9a-f]{64}', digest) or digest == '0' * 64):
                        raise ValueError('crossplay_catalog_invalid')
                    records.append((name, digest)); seen.add(name.casefold()); previous = name
                files = dict(records)
                executable, adapter = REQUIRED[edition]
                if (not all(name in files for name in (executable, adapter))
                        or crossplay_session.EXECUTABLE_EDITIONS.get(files[executable]) != edition):
                    raise ValueError('crossplay_catalog_invalid')
                profiles.append(tuple(records))
            encoded = json.dumps(data, ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('utf-8')
            if encoded != self.canonical: raise ValueError('crossplay_catalog_invalid')
        except (ValueError, UnicodeError, TypeError, KeyError, RecursionError) as error:
            raise ValueError('crossplay_catalog_invalid') from error
        object.__setattr__(self, 'digest', hashlib.sha256(encoded).digest())
        object.__setattr__(self, 'profiles', tuple(profiles))

    def admitted_files(self, edition):
        if self.digest.hex() not in APPROVED_DIGESTS:
            raise ValueError('crossplay_catalog_unapproved')
        if type(edition) is not int or edition not in (1, 2, 3):
            raise ValueError('crossplay_edition_mismatch')
        files = self.profiles[edition - 1]
        adapter = dict(files)[REQUIRED[edition][1]]
        if adapter not in crossplay_session.ADAPTER_PINS.get(edition, ()):
            raise ValueError('crossplay_adapter_unavailable')
        return files

    def verify(self, root, edition):
        files = self.admitted_files(edition)
        try:
            root=plain_asset(root)
            expected={name.casefold() for name,_ in files
                      if name.casefold().startswith(GAME_SCOPE[edition].casefold()+'/')}
            unused={name for name in expected if unused_by_game(name)}
            running=running_renderer(root)
            absent={name for name,pins in running.items() if ABSENT in pins}

            def scope_ok():
                # The only files besides the catalog are the pinned renderer files of a running game; a running
                # native game lacks only its d3d9.dll.
                names=asset_names(root,edition)
                return not (names-expected-set(running)) and not (expected-names-absent-unused)
            if not scope_ok():raise ValueError('crossplay_content_changed')
            for name,digest in files:
                if name.casefold() in absent and not (root/name).exists():continue
                if name.casefold() in unused:continue
                path=plain_asset(root/name);before=path.stat()
                if not path.is_file():raise ValueError('crossplay_content_changed')
                actual=compatibility.digest(path)
                if (actual!=digest and not self.renderer_adapter(edition,name,digest,actual)
                        and actual not in running.get(name.casefold(),())):
                    raise ValueError('crossplay_content_changed')
                path=plain_asset(path);after=path.stat()
                if (before.st_size,before.st_mtime_ns)!=(after.st_size,after.st_mtime_ns):
                    raise ValueError('crossplay_content_changed')
            for name,pins in running.items():
                path=root/name
                if name not in expected and path.is_file() and compatibility.digest(path) not in pins:
                    raise ValueError('crossplay_content_changed')
            if not scope_ok():raise ValueError('crossplay_content_changed')
        except (OSError,ValueError):
            raise ValueError('crossplay_content_changed') from None
        return self.digest

    @staticmethod
    def renderer_adapter(edition,name,expected,actual):
        # Exact supported adapter rebuilds retain the original room catalog ID.
        if edition not in REQUIRED or name!=REQUIRED[edition][1]:return False
        from platform_standalone import (GOLD,GOLD_DIRECTORY_CHOICE,GOLD_ROOM_MAPS,GOLD_ROOM_LOCK,GOLD_REBIND,GOLD_UNBIND_GUARDS,GOLD_ROOM_GROWTH,GOLD_COMMAND_RELAY,GOLD_FAILURE_LINE,GOLD_ROOM_START,GOLD_NEXT_ROOM,GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD,GOLD_SAVED_ROOM,GOLD_OPEN_ROOM,GOLD_LATE_BIND,GOLD_ROOM_WAIT,GOLD_LOBBY_ROOM,GOLD_ROOM_IPV4,GOLD_SHADOW_BIAS4,GOLD_ON12_MODE,GOLD_AI_READY,GOLD_SHADOW_BIAS,GOLD_BACKGROUND_PACING,GOLD_LOBBY_WAIT,GOLD_SAVED_REPLAY,GOLD_LOD400,GOLD_MIXED_START,GOLD_RC403,GOLD_RC405,GOLD_RC409,
                                         HISTORY_LOBBY_WAIT,HISTORY_LOD400,HISTORY_MIXED_START,HISTORY_RC405,HISTORY_RC409,
                                         HISTORY_SAVED_REPLAY,HISTORY_FRAME_PUMP,HISTORY_SHADOW_BIAS,HISTORY_ROOM_AI,HISTORY_SHADOW_BIAS4,HISTORY_LOBBY_ROOM,HISTORY_LATE_BIND,HISTORY_ROOM_MAPS,HISTORY_ROOM_LOCK,HISTORY_REBIND,HISTORY_UNBIND_GUARDS,HISTORY_ROOM_GROWTH,HISTORY_COMMAND_RELAY,HISTORY_FAILURE_LINE,HISTORY_ROOM_START,HISTORY_GUARDED_READ,HISTORY_SAVED_LOBBY,HISTORY_EIGHT_SEATS,HISTORY_SCARCE_GOODS,HISTORY_SMOOTH_LOD,HISTORY_SAVED_ROOM,HISTORY_OPEN_ROOM,HISTORY_NEXT_ROOM,HISTORY_ROOM_IPV4,LOD_GOLD,LOD_HISTORY)
        if edition==1:
            return expected==GOLD_RC403 and actual in (GOLD_RC405,LOD_GOLD,GOLD_RC409,GOLD_LOD400,GOLD_MIXED_START,GOLD_LOBBY_WAIT,GOLD_SAVED_REPLAY,GOLD_BACKGROUND_PACING,GOLD_SHADOW_BIAS,GOLD_AI_READY,GOLD_ON12_MODE,GOLD_SHADOW_BIAS4,GOLD_ROOM_IPV4,GOLD_DIRECTORY_CHOICE,GOLD_ROOM_MAPS,GOLD_ROOM_LOCK,GOLD_REBIND,GOLD_UNBIND_GUARDS,GOLD_ROOM_GROWTH,GOLD_COMMAND_RELAY,GOLD_FAILURE_LINE,GOLD_ROOM_START,GOLD_NEXT_ROOM,GOLD_SAVED_LOBBY,GOLD_EIGHT_SEATS,GOLD_SCARCE_GOODS,GOLD_TURN_START,GOLD_SAVED_TASKS,GOLD_SMOOTH_LOD,GOLD_SAVED_ROOM,GOLD_OPEN_ROOM,GOLD)
        return expected==HISTORY_RC405 and actual in (LOD_HISTORY,HISTORY_RC409,HISTORY_LOD400,HISTORY_MIXED_START,HISTORY_LOBBY_WAIT,HISTORY_SAVED_REPLAY,HISTORY_FRAME_PUMP,HISTORY_SHADOW_BIAS,HISTORY_ROOM_AI,HISTORY_SHADOW_BIAS4,HISTORY_LOBBY_ROOM,HISTORY_LATE_BIND,HISTORY_ROOM_MAPS,HISTORY_ROOM_LOCK,HISTORY_REBIND,HISTORY_UNBIND_GUARDS,HISTORY_ROOM_GROWTH,HISTORY_COMMAND_RELAY,HISTORY_FAILURE_LINE,HISTORY_ROOM_START,HISTORY_GUARDED_READ,HISTORY_SAVED_LOBBY,HISTORY_EIGHT_SEATS,HISTORY_SCARCE_GOODS,HISTORY_SMOOTH_LOD,HISTORY_SAVED_ROOM,HISTORY_OPEN_ROOM,HISTORY_NEXT_ROOM,HISTORY_ROOM_IPV4)


def read(path):
    path = compatibility.plain(path)
    if not path.is_file() or not 1 <= path.stat().st_size <= MAX_BYTES:
        raise ValueError('crossplay_catalog_invalid')
    with path.open('rb') as stream:
        raw = stream.read(MAX_BYTES + 1)
    return Catalog(raw)


def package_catalog(root, manifest):
    """A feature flag cannot promote an arbitrary catalog or ordinary adapter."""
    required = ('platform_independent', 'internet_easytier', 'gold_standalone',
                'steam_history', 'windows_helpers', 'game_directory', 'neo_logistics',
                'multiplayer_resume')
    if any(manifest.get(name) is not True for name in required):
        raise ValueError('crossplay_package_invalid')
    catalog = read(compatibility.plain(root) / PACKAGE_CATALOG)
    if catalog.digest.hex() not in APPROVED_DIGESTS:
        raise ValueError('crossplay_catalog_unapproved')
    files = manifest.get('files', {})
    for edition, profile in enumerate(catalog.profiles, 1):
        adapter = dict(profile)[REQUIRED[edition][1]]
        payload = ('payload/gold/payload/weplay_gold_startup.dll' if edition == 1
                   else 'payload/uplay_r1_loader.dll')
        actual=files.get(payload)
        if (adapter not in crossplay_session.ADAPTER_PINS.get(edition, ())
                or (actual!=adapter and not catalog.renderer_adapter(edition,REQUIRED[edition][1],adapter,actual))):
            raise ValueError('crossplay_adapter_unavailable')
    return catalog
