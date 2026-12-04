"""Stage a four-bot Kingfredo match from a verified Kingfredo build.

The staged pair keeps the build's Shr.bba and adds an automatic match setup,
an observer and Kingfredo's offline Lua policies to Interface.bba. Nothing in
the game copy changes here; run_bot_match.py installs and restores the pair.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(ROOT / 'tools/lan'), str(ROOT / 'tools/gold')]
from bba import Archive
import loading_screen  # Gold's guarded loading-screen lifecycle (optional candle)

_loader = importlib.util.spec_from_file_location(
    'interface_decoder', ROOT / 'tools/multiplayer-resume/interface_patch.py')
decoder = importlib.util.module_from_spec(_loader)
_loader.loader.exec_module(decoder)

MAP = 'Maps/Skirmish/s02_m06_Grassland_Mesa'
SPEEDS = (5, 10)
TELEMETRY_TURNS = 500
# Strategies built with the geologist goal also get the offline half-mine policy.
GEOLOGY_STRATEGIES = frozenset((
    'research-first', 'novice-supply', 'smaller-housing-buffer', 'fishing',
    'economy', 'frontier-defence',
))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def lua(name):
    return (HERE / name).read_text(encoding='utf-8')


def patched_interface(raw, report, portrait, geology, keep_open, speed=5, *, frontier_defence=False,
                      telemetry=None):
    if speed not in SPEEDS:
        raise ValueError('Choose 5x or 10x match speed.')
    turn_duration = 100 // speed
    archive = Archive(raw)
    changes = {}

    def edit(name, before, after):
        source, decoded, indices = decoder.decoded_view(changes.get(name, archive.read(name)))
        if decoded.count(before) != 1:
            raise ValueError(f'Unexpected automation anchor in {name}')
        start = decoded.index(before)
        changes[name] = (source[:indices[start]] + after + source[indices[start + len(before)]:]).encode()

    start = 'Script/local/start.lua'
    game = 'Script/local/menu/game.lua'
    edit(start, 'local l=e["require"]("local.tools.boot")',
         f'e.Opts.map="{MAP}";e.Opts.noMapInMainMenu=true\n'
         'local l=e["require"]("local.tools.boot")')
    output = json.dumps(report)
    edit(start, 'e["map"]["loadSetupMapConfig"](l["currentCommandLineMap"]())',
         f'do\nlocal kingfredoEmit=(function(...)\n{lua("match_sink.lua")}\nend)(e)\n'
         f'kingfredoEmit({output},"setup-start\\n")\n'
         f'local configureKingfredoMatch=function(...)\n{lua("match_setup.lua")}\nend\nconfigureKingfredoMatch(e)\n'
         f'kingfredoEmit({output},"setup-ready\\n")\nend\n')
    expect_portrait = 'true' if portrait else 'false'
    hold_result = 'true' if keep_open else 'false'
    modules = []
    policies = []
    if geology:
        modules.append(f'local kingfredoMines=(function(...)\n{lua("mine_policy.lua")}\nend)(e)\n')
        policies.append('kingfredoGuard("mines",kingfredoMines)')
    if frontier_defence:
        modules.append(f'local kingfredoDefence=(function(...)\n{lua("frontier_defence.lua")}\nend)(e)\n')
        policies.append('kingfredoGuard("frontier-defence",kingfredoDefence)')
    if telemetry:
        modules.append(f'local kingfredoTelemetry=(function(...)\n{lua("match_telemetry.lua")}\nend)'
                       f'(e,{json.dumps(telemetry)},{TELEMETRY_TURNS})\n')
        policies.append('kingfredoGuard("telemetry",kingfredoTelemetry)')
    # In map mode the game installs its own frame function and no turn function
    # (system.setUpdateFunctions(main.update, nil)). Wrap the setter so every
    # installed pair also runs the observer each frame and the policies each turn.
    turn_policies = ' '.join(policy + ';' for policy in policies)
    hooks = ('local kingfredoSetUpdates=e.system.setUpdateFunctions\n'
             'e.system.setUpdateFunctions=function(frame,turn)\n'
             '    return kingfredoSetUpdates(\n'
             '        function(...) if frame then frame(...) end '
             'kingfredoGuard("observer",kingfredoObserver.update) end,\n'
             f'        function(...) if turn then turn(...) end {turn_policies} end)\n'
             'end\n')
    edit(game, 'e["game"]={["callbacks"]=',
         f'local kingfredoEmit=(function(...)\n{lua("match_sink.lua")}\nend)(e)\n'
         # Each policy runs on its own; its first error goes to the debug stream.
         'local kingfredoFailed={}\n'
         'local function kingfredoGuard(name,policy) local ok,problem=pcall(policy) '
         'if not ok and not kingfredoFailed[name] then kingfredoFailed[name]=true '
         'kingfredoEmit("debug",name.." failed: "..tostring(problem).."\\n") end end\n'
         'kingfredoEmit("debug","game script loaded\\n")\n'
         f'local kingfredoObserver=(function(...)\n{lua("observe_match.lua")}\nend)'
         f'(e,{output},{expect_portrait},{hold_result},{turn_duration})\n'
         + ''.join(modules) +
         'local kingfredoOriginalEnd=e.gameEnd.create\n'
         'e.gameEnd.create=function(state)\n'
         '    kingfredoObserver.gameEnded(state)\n'
         '    return kingfredoOriginalEnd(state)\n'
         'end\n'
         + hooks +
         'e["game"]={["callbacks"]=')
    # startGame itself stays unchanged: an error there (e.g. an assert on the
    # queued turn duration) leaves the loading overlay up and stops all UI updates.
    if hashlib.sha256(archive.read(loading_screen.MEMBER)).hexdigest() == loading_screen.SOURCE:
        changes[loading_screen.MEMBER] = loading_screen.patch(archive.read(loading_screen.MEMBER))
    return archive.replace(changes), tuple(changes)


def prepare(source, destination, report, *, keep_open=False, speed=5, telemetry=None):
    """Write the staged archive pair and its receipt to the fresh destination."""
    receipt = json.loads((source / 'build.json').read_text(encoding='utf-8'))
    shr = (source / 'Shr.bba').read_bytes()
    interface = (source / 'Interface.bba').read_bytes()
    if receipt.get('profile') != 'Kingfredo' or receipt.get('output_sha256') != {
            'Shr.bba': digest(shr), 'Interface.bba': digest(interface)}:
        raise ValueError('Select an unchanged Kingfredo build directory.')
    strategy = receipt.get('strategy')
    result, changed = patched_interface(
        interface, report, bool(receipt.get('portrait')), strategy in GEOLOGY_STRATEGIES,
        keep_open, speed, frontier_defence=strategy == 'frontier-defence', telemetry=telemetry)
    receipt['output_sha256']['Interface.bba'] = digest(result)
    receipt['match_scripts'] = list(changed)
    receipt['close_mode'] = 'user' if keep_open else 'automatic'
    receipt['turn_duration_ms'] = 100 // speed
    receipt['telemetry'] = telemetry
    destination.mkdir(parents=True)
    (destination / 'Shr.bba').write_bytes(shr)
    (destination / 'Interface.bba').write_bytes(result)
    (destination / 'build.json').write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    return receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('built_archives', type=Path, help='Kingfredo build directory with build.json')
    parser.add_argument('destination', type=Path, help='New directory for the staged pair')
    parser.add_argument('--report', default='kingfredo-scores.csv',
                        help='Score file name the observer writes through the game')
    parser.add_argument('--telemetry', help='Also write per-AI economy telemetry to this file name')
    parser.add_argument('--speed', type=int, choices=SPEEDS, default=5)
    parser.add_argument('--keep-open', action='store_true', help='Leave the result screen open')
    args = parser.parse_args()
    if args.destination.exists():
        parser.exit(1, 'Choose a fresh destination directory.\n')
    try:
        receipt = prepare(args.built_archives, args.destination, args.report,
                          keep_open=args.keep_open, speed=args.speed,
                          telemetry=args.telemetry)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f'{error}\n')
    print(f'Staged four-bot match for strategy {receipt.get("strategy")}.')


if __name__ == '__main__':
    main()
