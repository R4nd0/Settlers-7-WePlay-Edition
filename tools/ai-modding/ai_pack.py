"""The WePlay AI pack: Kingfredo and the four WePlay AIs for an installed game copy.

A pure, deterministic transform of a game copy's Interface.bba and Shr.bba:

- Shr.bba gains the strategy folders under Config/AI/ and the five portrait
  textures, written with bba.Archive.add (no external packer). Shared goals that
  the WePlay AIs replace leave reach; the original AIs get them as own copies;
- Interface.bba gains the AI name profiles in Script/profiles/ainames.lua and
  the portrait lookups in Script/local/ui/iconFactory.lua.

The archives contain data derived from the player's own game files, so the
installer runs this on the player's machine. The original AI configuration is
byte-identical in Gold, Ubisoft History and Steam History, and the result is
the same strategy content in all three editions, which every client of a
multiplayer game needs. Lab-only parts (town sector focus, native plans) are
not part of the pack.
"""
import hashlib
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / 'lan'))
from bba import Archive  # noqa: E402
import build_kingfredo  # noqa: E402
import weplay_ais  # noqa: E402
sys.path.insert(0, str(HERE.parent / 'eight-players'))
import eight_pack  # noqa: E402

FORMAT = 'weplay-ai-pack-v1'
STRATEGY = 'conqueror'
# Installed packages carry the portraits next to this module; the repository keeps them in assets/modding.
PACKAGED_PORTRAITS = HERE / 'portraits'
PORTRAITS = ('kingfredo', *(profile.slug for profile in weplay_ais.PROFILES))


def portrait(slug):
    packaged = PACKAGED_PORTRAITS / f'{slug}_portrait.png'
    if packaged.is_file():
        return packaged.read_bytes()
    return (HERE.parents[1] / 'assets/modding' / f'{slug}_portrait.png').read_bytes()


def parts(shr):
    """({changed original member: bytes}, {added member: bytes}) of the pack, for one game copy.

    The order of the added members is part of the pack: the game reads goals in the order of the archive
    directory, so the installers keep the order of the matches the pack was tested in."""
    archive = Archive(shr)
    files = build_kingfredo.strategy(archive, STRATEGY)
    files[build_kingfredo.PORTRAIT_ENTRY] = portrait('kingfredo')
    for profile in weplay_ais.PROFILES:
        strategy, _, _ = weplay_ais.strategy_files(archive, profile)
        files.update(strategy)
        files[profile.portrait_entry] = portrait(profile.slug)
    return build_kingfredo.finish(archive, files)


def contents(shr):
    """{archive member: bytes} that the pack adds to Shr.bba, for one game copy."""
    return parts(shr)[1]


def manifest(shr):
    """The pack's identity: every added member with its digest, and the AI revisions."""
    archive = Archive(shr)
    revisions = {'Kingfredo': build_kingfredo.STRATEGY_REVISION}
    for profile in weplay_ais.PROFILES:
        revisions[profile.name] = weplay_ais.strategy_files(archive, profile)[1]
    changed, added = parts(shr)
    sha = lambda files: {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}
    return {
        **({'changed': sha(changed)} if changed else {}),
        'format': FORMAT,
        'strategy': STRATEGY,
        'revisions': revisions,
        'profiles': ['Kingfredo', *(profile.name for profile in weplay_ais.PROFILES)],
        'files': sha(added),
        'interface_lua_sha256': hashlib.sha256(
            build_kingfredo.PROFILE + build_kingfredo.PORTRAIT_LOOKUP
            + b''.join(weplay_ais.profile_lua(p) + weplay_ais.portrait_lua(p) for p in weplay_ais.PROFILES)
        ).hexdigest(),
    }


def digest(shr):
    """One SHA-256 for the pack; equal on every client that may play together."""
    canonical = json.dumps(manifest(shr), sort_keys=True, separators=(',', ':')).encode('ascii')
    return hashlib.sha256(canonical).hexdigest()


def build(shr, interface):
    """Return (Shr.bba, Interface.bba) with the pack; the inputs stay unchanged."""
    if any(name.casefold().startswith('config/ai/kingfredo/') for name in Archive(shr).entries):
        raise ValueError('ai_pack_already_installed')
    changed, added = parts(shr)
    shr_out = Archive(Archive(shr).replace(changed) if changed else shr).add(added)
    interface_out = build_kingfredo.build_interface(interface, weplay_ais.PROFILES)
    return shr_out, interface_out


PINS_FILE = HERE / 'ai-pack-pins.json'


def pins():
    """Release pins: input and output archive digests per edition and the pack digest."""
    value = json.loads(PINS_FILE.read_text(encoding='utf-8'))
    if value.get('format') != 'weplay-ai-pack-pins-v1' or set(value.get('editions', {})) != {'gold', 'history'}:
        raise ValueError('ai_pack_pins_invalid')
    return value


def apply(root, edition):
    """Add the pack to a prepared copy below root; inputs and outputs must match the release pins.

    The step for up to eight players (tools/eight-players/eight_pack.py) follows at once; the pinned outputs are the
    archives after it. It also changes Videos3.bba, which carries the new maps.

    Returns {relative archive path: new digest} for the caller's file records.
    The archives are written only after both results matched their pins.
    """
    value = pins()
    pinned = value['editions'][edition]
    folder = Path(root) / pinned['folder']
    names = {path.name.lower(): path for path in folder.iterdir()}
    interface, shr = names['interface.bba'], names['shr.bba']
    interface_raw, shr_raw = interface.read_bytes(), shr.read_bytes()
    sha = lambda data: hashlib.sha256(data).hexdigest()
    interface_old, shr_old = sha(interface_raw), sha(shr_raw)
    if interface_old not in pinned['interface'] or shr_old not in pinned['shr']:
        raise ValueError('ai_pack_source_changed')
    if digest(shr_raw) != value['pack']:
        raise ValueError('ai_pack_changed')
    videos = names['videos3.bba']
    videos_old = sha(videos.read_bytes())
    if videos_old not in pinned['videos']:
        raise ValueError('ai_pack_source_changed')
    shr_new, interface_new, videos_new = eight_pack.build(folder, *build(shr_raw, interface_raw))
    if (sha(interface_new) != pinned['interface'][interface_old] or sha(shr_new) != pinned['shr'][shr_old]
            or sha(videos_new) != pinned['videos'][videos_old]):
        raise ValueError('ai_pack_output_changed')
    videos.write_bytes(videos_new)
    shr.write_bytes(shr_new)
    interface.write_bytes(interface_new)
    base = pinned['folder']
    return {f'{base}/{interface.name}': sha(interface_new), f'{base}/{shr.name}': sha(shr_new),
            f'{base}/{videos.name}': sha(videos_new)}


def installed_digests(edition):
    """New digest of 'interface', 'shr' and 'videos' after the pack, for installed-copy checks."""
    pinned = pins()['editions'][edition]
    return {kind: next(iter(pinned[kind].values())) for kind in ('interface', 'shr', 'videos')}
