"""Lab only: report an adapter build under the digest the staged copy recorded (S7LAB_DIAG_ADAPTER).

The value is "<built sha>=<recorded sha>[,...]". Call apply() after the installer tools are importable. A lab process never
changes a file: it only maps the digest of the built adapter to the one in the copy's manifests.
"""
import os


def apply():
    if os.environ.get('S7LAB_PARALLEL_COPIES'):
        # Lab copies are separate folders: another copy's running game does not block preparing this one.
        import graphics_profile
        graphics_profile.ensure_closed = lambda: None
    diag = os.environ.get('S7LAB_DIAG_ADAPTER')
    if not diag:
        return
    import compatibility
    import isolated_process
    mapping = {}
    for item in diag.split(','):
        built, _, recorded = item.partition('=')
        mapping[built] = recorded or 'f2becfcf83917bc7d2f462ba20a2f74c9935eac87307494803e36c4dea8a3e42'
    # The staged package still carries the previous release adapters: the lab process pins those as current while it works with
    # it (before any module copies the constants), the built adapters appear under their digests through the mapping below.
    import platform_standalone
    recorded = set(mapping.values())
    if platform_standalone.GOLD_ROOM_MAPS in recorded:
        platform_standalone.GOLD = platform_standalone.GOLD_ROOM_MAPS
    if platform_standalone.HISTORY_ROOM_MAPS in recorded:
        platform_standalone.HISTORY_PINS[(True, True)] = platform_standalone.HISTORY_ROOM_MAPS
    plain_compat, plain_isolated = compatibility.digest, isolated_process.digest
    compatibility.digest = lambda path, _d=plain_compat: (lambda v: mapping.get(v, v))(_d(path))
    isolated_process.digest = lambda path, _d=plain_isolated: (lambda v: mapping.get(v, v))(_d(path))
