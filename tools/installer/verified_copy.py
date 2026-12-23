"""Verify the game copy without re-reading files that did not change.

Owner decision 2026-12-07: every game start re-hashed the whole ~6 GB copy,
up to twice per start (about 3.5 minutes each on a hard disk). An install,
update or repair reads every byte of the new copy once, right after writing it
(installing()), and a full byte check runs on request ("Spieldateien pruefen"). In between, a file whose size, modification time and
file ID are unchanged since its last successful full check is trusted; every
other file is hashed again. A file changed without touching those three
values (disk bit rot, deliberate tampering) is found by the next full check.

This module is backend-only on purpose: compatibility.py and the launch
modules are copied into the game copy and part of its package identity, so
changing them would force every player to rebuild the copy.

The record holds machine-specific file IDs. It lives in the launcher's State
folder, never inside the game copy (exports must stay free of local data).
A copy without a registered record is checked in full, as before.
"""
import hashlib
import json
import os
import threading
from contextlib import contextmanager
from pathlib import Path

import compatibility

FORMAT = 's7-verified-stamps-v1'
RECORD_LIMIT = 8 * 1024 * 1024
PROGRESS_STEP = 32 * 1024 * 1024
BLOCK = 1024 * 1024
KNOWN_LIMIT = 100000

_full_verify = compatibility.verify
_full_digest = compatibility.digest
_records = {}
# Files this process proved equal to a known hash (a copy check, or a crossplay catalog check that read them):
# normalized path -> (stamp, sha256 hex). A file whose stamp still matches is not read again by a catalog check.
_known = {}
_known_lock = threading.Lock()
_trusting = threading.local()


def _key(root):
    return str(compatibility.plain(root)).casefold()


def _path_key(path):
    return os.path.normcase(os.path.abspath(os.fspath(path)))


def learn(path, item, sha):
    """path had this stamp while it was proven to hash to sha."""
    with _known_lock:
        if len(_known) >= KNOWN_LIMIT:
            _known.clear()
        _known[_path_key(path)] = (list(item), sha)


def _proven_now(path, item):
    with _known_lock:
        known = _known.get(_path_key(path))
    return known[1] if known is not None and known[0] == item else None


def known_digest(path):
    """compatibility.digest inside a crossplay catalog check: the proven hash of a file whose size, modification
    time and file ID are unchanged since this process checked it (owner decision 2026-12-20, the same trust as the
    game start since 2026-12-07); every other file is read, and remembered when it did not change while read."""
    try:
        before = stamp(path)
    except (OSError, TypeError, ValueError):
        return _full_digest(path)
    with _known_lock:
        item = _known.get(_path_key(path))
    if item is not None and item[0] == before:
        return item[1]
    sha = _full_digest(path)
    try:
        if stamp(path) == before:
            learn(path, before, sha)
    except OSError:
        pass
    return sha


def _digest(path):
    return known_digest(path) if getattr(_trusting, 'depth', 0) else _full_digest(path)


@contextmanager
def installing(gold_support=None):
    """One install or update: every byte that was written or copied is read once, not three to five times.

    Preparing a copy hashed each file after copying it, again for the copy's inventory and again for the final check;
    with a 6 GB game that was most of the time of an update. Inside this block a file this process has hashed already
    is not read again while its size, modification time and file ID are the same. Gold's bundled installer has its own
    digest; it is replaced for the block only."""
    replaced = []
    loader = getattr(gold_support, 'module', None)

    def module(app, **options):
        runtime = loader(app, **options)
        gold = getattr(runtime, 'gold', None)
        if gold is not None and getattr(gold, 'digest', None) not in (None, known_digest):
            replaced.append((gold, gold.digest))
            gold.digest = known_digest
        return runtime

    _trusting.depth = getattr(_trusting, 'depth', 0) + 1
    if loader is not None:
        gold_support.module = module
    try:
        yield
    finally:
        _trusting.depth -= 1
        if loader is not None:
            gold_support.module = loader
        for gold, original in replaced:
            gold.digest = original


def proven(root, record, manifest):
    """Names (lower case) -> sha256 of the files whose stamp is still the one of the copy's last successful check.

    manifest: the copy's own file list, name -> sha256, as History's compatibility.json or Gold's gold-install.json
    has it. For the removal of an old copy: every other file is read before it is deleted."""
    try:
        names = sorted(manifest)
        gold = hashlib.sha256(json.dumps(manifest, sort_keys=True).encode('utf-8')).hexdigest()
        saved = recorded(Path(record), compatibility.fingerprint(manifest)) or recorded(Path(record), gold)
    except (TypeError, ValueError, UnicodeError):
        return {}
    found = {}
    for name in names:
        try:
            if name in saved and saved[name] == stamp(Path(root) / name):
                found[name.lower()] = manifest[name]
        except OSError:
            pass
    return found


def register(root, record):
    """Use this record file for the copy at root in this process."""
    _records[_key(root)] = Path(record)


def entries(root, directories=compatibility.ROOTS):
    """The same files, order and refusals as compatibility.inventory."""
    root = compatibility.plain(root)
    found = []
    keys = set()
    for directory in directories:
        start = compatibility.plain(root / directory)
        if not start.is_dir():
            raise ValueError('Ein benoetigter Ordner fehlt: ' + directory)
        stack = [start]
        while stack:
            for path in sorted(stack.pop().iterdir()):
                compatibility.plain(path)
                if path.is_dir():
                    stack.append(path)
                elif path.is_file():
                    key = path.relative_to(root).as_posix().lower()
                    if key in keys:
                        raise ValueError('Mehrdeutiger Dateiname im Testordner.')
                    keys.add(key)
                    found.append((key, path))
                else:
                    raise ValueError('Unbekannter Dateityp im Testordner.')
    return found


def stamp(path):
    info = os.stat(path)
    return [info.st_size, info.st_mtime_ns, info.st_ino]


def recorded(path, content_id):
    """Stamps of files proven equal to this manifest, or {} when unusable."""
    try:
        if path.stat().st_size > RECORD_LIMIT:
            return {}
        value = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}
    if (not isinstance(value, dict) or value.get('format') != FORMAT
            or value.get('content_id') != content_id or not isinstance(value.get('files'), dict)):
        return {}
    files = {}
    for name, item in value['files'].items():
        if (isinstance(name, str) and isinstance(item, list) and len(item) == 3
                and all(type(part) is int and part >= 0 for part in item)):
            files[name] = item
    return files


def remember(path, content_id, stamps):
    temporary = path.with_name(path.name + '.tmp')
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        compatibility.plain(path.parent)
        temporary.write_text(json.dumps({'format': FORMAT, 'content_id': content_id, 'files': stamps},
                                        sort_keys=True, separators=(',', ':')), encoding='utf-8')
        os.replace(temporary, path)
    except (OSError, ValueError):
        # The record only saves time. Without it the next check is full.
        try:
            temporary.unlink(missing_ok=True)
        except OSError:
            pass


def forget(path):
    try:
        path.unlink(missing_ok=True)
    except OSError:
        pass


def digest(path, advance):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(BLOCK), b''):
            result.update(block)
            advance(len(block))
    return result.hexdigest()


def verify(root, *, progress=None, full=False, record=None):
    """Same contract as compatibility.verify: return the manifest or raise.

    progress(current_bytes, total_bytes) is called while files are hashed; an
    exception raised by it (e.g. a cancellation) stops the check.
    """
    root = compatibility.plain(root)
    expected = compatibility.load(compatibility.plain(root / 'compatibility.json'))
    if record is None:
        record = _records.get(_key(root))
    if record is not None:
        record = compatibility.plain(record)
    found = entries(root)
    before = {key: stamp(path) for key, path in found}
    saved = {} if full or record is None else recorded(record, expected['content_id'])
    wanted = expected['files']
    files = {}
    pending = []
    for key, path in found:
        if key in wanted and saved.get(key) == before[key]:
            files[key] = wanted[key]
        elif not full and getattr(_trusting, 'depth', 0) and _proven_now(path, before[key]):
            files[key] = _proven_now(path, before[key])
        else:
            pending.append((key, path))
    total = sum(before[key][0] for key, _ in pending)
    state = {'done': 0, 'reported': 0}

    def advance(count):
        state['done'] += count
        if progress is not None and state['done'] - state['reported'] >= PROGRESS_STEP:
            state['reported'] = state['done']
            progress(state['done'], total)

    if progress is not None and pending:
        progress(0, total)
    for key, path in pending:
        files[key] = digest(path, advance)
    if progress is not None and pending:
        progress(total, total)
    actual = {'format': compatibility.FORMAT, 'content_id': compatibility.fingerprint(files), 'files': files}
    changed = compatibility.compare(expected, actual)
    if changed:
        if record is not None:
            forget(record)
        raise compatibility.InventoryMismatch(expected['files'], files, changed)
    unchanged = {key: stamp(path) for key, path in found} == before
    if unchanged:
        # Record only what did not change while it was being read.
        for key, path in found:
            if key in wanted:
                learn(path, before[key], wanted[key])
        if record is not None and saved != before:
            remember(record, expected['content_id'], before)
    return expected


def files_check(original, *, record, full=False, progress=None):
    """Wrap a per-file manifest check (Gold's verified_files) with the same record.

    original(root, files, folders) raises ValueError when a listed file is
    missing or differs. Files whose stamp matches the record of this exact
    manifest are not passed to it again; the rest are checked one by one, so
    progress(current_bytes, total_bytes) can report and cancel between files.
    """
    record = compatibility.plain(record)

    def check(root, files, folders):
        if not isinstance(files, dict) or not 1 <= len(files) <= 20000:
            return original(root, files, folders)
        root = compatibility.plain(root)
        try:
            content_id = hashlib.sha256(json.dumps(files, sort_keys=True).encode('utf-8')).hexdigest()
        except (TypeError, ValueError):
            return original(root, files, folders)
        saved = {} if full else recorded(record, content_id)
        before = {}
        for name in files:
            try:
                before[name] = stamp(root / name)
            except (OSError, ValueError, TypeError):
                pass
        pending = [name for name in files if name not in before or saved.get(name) != before[name]]
        total = sum(before[name][0] for name in pending if name in before)
        done = 0
        if progress is not None and pending:
            progress(0, total)
        for name in pending:
            try:
                original(root, {name: files[name]}, folders)
            except ValueError:
                forget(record)
                raise
            done += before[name][0] if name in before else 0
            if progress is not None:
                progress(done, total)
        try:
            unchanged = all(stamp(root / name) == before[name] for name in files)
        except (OSError, KeyError):
            unchanged = False
        if unchanged:
            for name in files:
                learn(root / name, before[name], files[name])
            if pending or saved != before:
                remember(record, content_id, before)

    return check


def gold_verify(gold_support, package, root, *, record, full=False, progress=None):
    """gold_support.verify with Gold's verified_files wrapped by files_check.

    Done here and not in gold_support.py: that file is part of the package
    identity of platform-independent packages, so changing it would make every
    player rebuild the game copy.
    """
    original = gold_support.module

    def module(app, **options):
        # Only the first load is verify_root's; later loads (package checks)
        # have other manifests and must not share this record.
        gold_support.module = original
        runtime = original(app, **options)
        runtime.verified_files = files_check(runtime.verified_files, record=record, full=full, progress=progress)
        return runtime

    gold_support.module = module
    try:
        return gold_support.verify(package, root)
    finally:
        gold_support.module = original


def install():
    """Route this backend process's compatibility.verify through the record.

    The launch modules (launch_lan, launch_auto_lan, graphics_profile, ...)
    run in-process and call compatibility.verify(root) themselves.
    """
    if getattr(compatibility.verify, 'verified_copy', False):
        return

    def cached(root):
        return verify(root)

    cached.verified_copy = True
    cached.__doc__ = verify.__doc__
    compatibility.verify = cached
    install_catalog()


def install_catalog():
    """Let this process's crossplay catalog checks reuse what its copy checks proved (owner decision 2026-12-20).

    A lobby create or join checked the whole catalog (about 6 GB) twice per click, although the game start had
    just checked the same files. Inside Catalog.verify, compatibility.digest takes known_digest; everywhere else
    (adapter pins, executable identity, full checks) it still reads the file. Done here and not in
    crossplay_content.py: that file is part of the game copy's identity."""
    try:
        import crossplay_content
    except ImportError:  # a package without crossplay
        return
    if not getattr(compatibility.digest, 'verified_copy', False):
        _digest.verified_copy = True
        compatibility.digest = _digest
    original = crossplay_content.Catalog.verify
    if getattr(original, 'verified_copy', False):
        return

    def verify_catalog(self, root, edition):
        _trusting.depth = getattr(_trusting, 'depth', 0) + 1
        try:
            return original(self, root, edition)
        finally:
            _trusting.depth -= 1

    verify_catalog.verified_copy = True
    verify_catalog.__doc__ = original.__doc__
    crossplay_content.Catalog.verify = verify_catalog
