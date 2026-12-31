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
sys.path.insert(0, str(ROOT / 'tools/lan'))
from bba import Archive

_loader = importlib.util.spec_from_file_location(
    'interface_decoder', ROOT / 'tools/multiplayer-resume/interface_patch.py')
decoder = importlib.util.module_from_spec(_loader)
_loader.loader.exec_module(decoder)

MAP = 'Maps/Skirmish/s02_m06_Grassland_Mesa'
SPEEDS = (5, 10, 20, 50)  # AI testing runs at 20x (5 ms per turn) or 50x (2 ms)
TELEMETRY_TURNS = 500
# Strategies built with the geologist goal also get the offline half-mine policy.
GEOLOGY_STRATEGIES = frozenset((
    'research-first', 'novice-supply', 'smaller-housing-buffer', 'fishing',
    'economy', 'frontier-defence', 'variable-probe', 'native-noop', 'native-surplus', 'conqueror',
))


def digest(data):
    return hashlib.sha256(data).hexdigest()


def lua(name):
    return (HERE / name).read_text(encoding='utf-8')


DEFAULT_ROSTER = ('Kingfredo', 'Field Marshal Ludowig', 'Princess Zoe', 'King Balderus')


def lua_roster(roster):
    if len(roster) != 4 or not all(isinstance(name, str) and name and all(
            32 <= ord(c) < 127 and c not in '"\\' for c in name) for name in roster):
        raise ValueError('The roster needs four plain AI display names.')
    return '{' + ','.join(f'"{name}"' for name in roster) + '}'


def lua_teams(teams):
    """One team number per slot (1-4), or None for one team each."""
    if teams is None:
        return 'nil'
    if len(teams) != 4 or not all(isinstance(team, int) and 1 <= team <= 4 for team in teams):
        raise ValueError('Teams need four numbers from 1 to 4, one per slot.')
    return '{' + ','.join(map(str, teams)) + '}'


def patched_interface(raw, report, portrait, geology, keep_open, speed=5, *, frontier_defence=False,
                      telemetry=None, roster=DEFAULT_ROSTER, map_name=MAP, town_focus=None, teams=None,
                      global_script=None, buyers=None):
    if not map_name.startswith('Maps/Skirmish/') or not all(c.isalnum() or c in '/_' for c in map_name):
        raise ValueError('Choose a skirmish map such as Maps/Skirmish/s02_m06_Grassland_Mesa.')
    if speed not in SPEEDS:
        raise ValueError('Choose 5x, 10x, 20x or 50x match speed.')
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
         f'e.Opts.map="{map_name}";e.Opts.noMapInMainMenu=true\n'
         'local l=e["require"]("local.tools.boot")')
    output = json.dumps(report)
    edit(start, 'e["map"]["loadSetupMapConfig"](l["currentCommandLineMap"]())',
         f'do\nlocal kingfredoEmit=(function(...)\n{lua("match_sink.lua")}\nend)(e)\n'
         f'kingfredoEmit({output},"setup-start\\n")\n'
         f'local configureKingfredoMatch=function(...)\n{lua("match_setup.lua")}\nend\n'
         f'configureKingfredoMatch(e,{lua_roster(roster)},"{map_name}",{lua_teams(teams)})\n'
         f'kingfredoEmit({output},"setup-ready\\n")\nend\n')
    # The observer checks Kingfredo's portrait in the first seat.
    expect_portrait = 'true' if portrait and roster[0] == 'Kingfredo' else 'false'
    hold_result = 'true' if keep_open else 'false'
    modules = []
    policies = []
    # Every module is built under protection (a coroutine; pcall never returns in this game): one that fails must never stop game.lua,
    # or startGame is missing and the loading overlay stays up.
    if geology:
        modules.append(f'kingfredoMines=kingfredoBuild("mines",function(...)\n{lua("mine_policy.lua")}\n'
                       'end,e) or kingfredoMines\n')
        policies.append('kingfredoGuard("mines",kingfredoMines)')
    if frontier_defence:
        modules.append(f'kingfredoDefence=kingfredoBuild("frontier-defence",function(...)\n'
                       f'{lua("frontier_defence.lua")}\nend,e) or kingfredoDefence\n')
        policies.append('kingfredoGuard("frontier-defence",kingfredoDefence)')
    if town_focus:
        sectors, factor = town_focus
        if not all(isinstance(sector, int) for sector in sectors) or not 0 < float(factor) <= 100:
            raise ValueError('Town focus needs sector numbers and a factor up to 100.')
        town_list = ','.join(map(str, sectors))
        modules.append(f'kingfredoTown=kingfredoBuild("town-focus",function(...)\n{lua("town_focus.lua")}\n'
                       f'end,e,{{{town_list}}},{float(factor)}) or kingfredoTown\n')
        policies.append('kingfredoGuard("town-focus",kingfredoTown)')
    if global_script:
        # The global state cannot read teams; the local script sends them once.
        modules.append(f'kingfredoRoster=kingfredoBuild("team-roster",function(...)\n{lua("team_roster.lua")}\n'
                       'end,e) or kingfredoRoster\n')
        policies.append('kingfredoGuard("team-roster",kingfredoRoster)')
    if buyers:
        # {player name: 'bribe' | 'clerics' | 'both'}: takes neutral sectors without soldiers.
        if not all(name in roster and mode in ('bribe', 'clerics', 'both') for name, mode in buyers.items()):
            raise ValueError('Sector buyers need players of the roster and bribe, clerics or both.')
        table = ','.join(f'[{json.dumps(name)}]={json.dumps(mode)}' for name, mode in sorted(buyers.items()))
        modules.append(f'kingfredoBuyer=kingfredoBuild("sector-buyer",function(...)\n{lua("sector_buyer.lua")}\n'
                       f'end,e,{{{table}}},600,kingfredoEmit) or kingfredoBuyer\n')
        policies.append('kingfredoGuard("sector-buyer",kingfredoBuyer)')
    if telemetry:
        modules.append(f'kingfredoTelemetry=kingfredoBuild("telemetry",function(...)\n'
                       f'{lua("match_telemetry.lua")}\nend,e,{json.dumps(telemetry)},{TELEMETRY_TURNS})'
                       ' or kingfredoTelemetry\n')
        policies.append('kingfredoGuard("telemetry",kingfredoTelemetry)')
    # The original anchors that the Codex lab runs used with a working HUD:
    # the observer runs inside the game's default systems update each frame and
    # the policies after the game's own turn update. startGame keeps its order;
    # only the requested turn duration is queued after setUpdateFunctions (no
    # assert: the getter may still report the old value in that update).
    turn_update = 'l.updateTurn'
    if policies:
        turn_update = 'function(...) l.updateTurn(...); ' + ' '.join(p + ';' for p in policies) + ' end'
    hooks = ''
    edit(game, 'e["game"]={["callbacks"]=',
         f'local kingfredoEmit=(function(...)\n{lua("match_sink.lua")}\nend)(e)\n'
         # Each policy runs on its own; its first error goes to the debug stream.
         'local kingfredoFailed={}\n'
         'local function kingfredoGuard(name,policy) local ok,problem=_G.KingfredoProtect(policy) '
         'if not ok and not kingfredoFailed[name] then kingfredoFailed[name]=true '
         'kingfredoEmit("debug",name.." failed: "..tostring(problem).."\\n") end end\n'
         'kingfredoEmit("debug","game script loaded\\n")\n'
         'local kingfredoObserver={update=function() end,configureSpeed=function() end,gameEnded=function() end}\n'
         'local kingfredoMines,kingfredoDefence,kingfredoTelemetry,kingfredoTown,kingfredoRoster,kingfredoBuyer='
         'function() end,function() end,function() end,function() end,function() end,function() end\n'
         'local function kingfredoBuild(name,build,...)\n'
         '    local ok,result=_G.KingfredoProtect(build,...)\n'
         '    if ok then kingfredoEmit("debug",name.." ready\\n") return result end\n'
         '    kingfredoEmit("debug",name.." unavailable: "..tostring(result).."\\n")\n'
         'end\n'
         'kingfredoEmit("debug","building modules\\n")\n'
         'do local kingfredoOk,kingfredoProblem=_G.KingfredoProtect(function()\n'
         f'kingfredoObserver=kingfredoBuild("observer",function(...)\n{lua("observe_match.lua")}\nend,'
         f'e,{output},{expect_portrait},{hold_result},{turn_duration}) or kingfredoObserver\n'
         + ''.join(modules) +
         'end)\n'
         'if not kingfredoOk then kingfredoEmit("debug","module setup error: "..tostring(kingfredoProblem).."\\n") end end\n'
         'kingfredoGuard("game-end hook",function()\n'
         '    local original=e.gameEnd.create\n'
         '    e.gameEnd.create=function(state) _G.KingfredoProtect(kingfredoObserver.gameEnded,state) return original(state) end\n'
         'end)\n'
         'kingfredoEmit("debug","game hooks ready\\n")\n'
         + hooks +
         'e["game"]={["callbacks"]=')
    edit(game, 'e["game"]["updateDefaultSystems"]()',
         'e.game.updateDefaultSystems();kingfredoGuard("observer",kingfredoObserver.update);')
    edit(game, 'e["system"]["setUpdateFunctions"](l["update"],l["updateTurn"])',
         f'e.system.setUpdateFunctions(l.update,{turn_update});kingfredoGuard("speed",kingfredoObserver.configureSpeed);')
    if global_script:
        # A per-turn hook in the global (simulation) Lua state, which every client
        # runs in lockstep: the module returns a function called each turn before
        # the game's own turn update. Its errors go to the debug stream once.
        edit('Script/globalState.lua', 'function GlobalCallback_OnTurnUpdate()',
             'local weplayEmit=(function(...)\n' + lua('match_sink.lua') + '\nend)()\n'
             'local weplayHook,weplayFailed=nil,false\n'
             'do local ok,result=_G.KingfredoProtect(function(...)\n' + lua(global_script) + '\nend,weplayEmit)\n'
             'if ok then weplayHook=result weplayEmit("debug","global hook ready\\n") '
             'else weplayEmit("debug","global hook unavailable: "..tostring(result).."\\n") end end\n'
             'function GlobalCallback_OnTurnUpdate() if weplayHook and not weplayFailed then '
             'local ok,problem=_G.KingfredoProtect(weplayHook) if not ok then weplayFailed=true '
             'weplayEmit("debug","global hook failed: "..tostring(problem).."\\n") end end '
             'WePlayOriginalTurnUpdate() end\n'
             'function WePlayOriginalTurnUpdate()')
    return archive.replace(changes), tuple(changes)


def town_sectors(maps_archive, map_name):
    """Sector numbers of the map's town sector victory points (MapConfigData.xml)."""
    import xml.etree.ElementTree as ET
    config = ET.fromstring(Archive(maps_archive).read(f'{map_name}/MapConfigData.xml'))
    return [int(point.findtext('Value')) for point in config.iter('VictoryPoint')
            if point.findtext('ProfileName') == 'TownSector' and (point.findtext('Value') or '').isdigit()]


def prepare(source, destination, report, *, keep_open=False, speed=5, telemetry=None, policies=True,
            roster=DEFAULT_ROSTER, map_name=MAP, town_focus=None, teams=None, global_script=None, buyers=None):
    """Write the staged archive pair and its receipt to the fresh destination."""
    receipt = json.loads((source / 'build.json').read_text(encoding='utf-8'))
    shr = (source / 'Shr.bba').read_bytes()
    interface = (source / 'Interface.bba').read_bytes()
    if receipt.get('profile') != 'Kingfredo' or receipt.get('output_sha256') != {
            'Shr.bba': digest(shr), 'Interface.bba': digest(interface)}:
        raise ValueError('Select an unchanged Kingfredo build directory.')
    strategy = receipt.get('strategy')
    result, changed = patched_interface(
        interface, report, bool(receipt.get('portrait')), policies and strategy in GEOLOGY_STRATEGIES,
        keep_open, speed, frontier_defence=policies and strategy == 'frontier-defence', telemetry=telemetry,
        roster=roster, map_name=map_name, town_focus=town_focus, teams=teams, global_script=global_script,
        buyers=buyers)
    receipt['output_sha256']['Interface.bba'] = digest(result)
    receipt['match_scripts'] = list(changed)
    receipt['close_mode'] = 'user' if keep_open else 'automatic'
    receipt['turn_duration_ms'] = 100 // speed
    receipt['telemetry'] = telemetry
    # Without the lab-only Lua policies the match shows what multiplayer games get.
    receipt['lab_policies'] = policies
    receipt['roster'] = list(roster)
    receipt['teams'] = list(teams) if teams else None
    receipt['global_script'] = global_script
    receipt['sector_buyers'] = dict(buyers) if buyers else None
    receipt['map'] = map_name
    receipt['town_focus'] = list(town_focus) if town_focus else None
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
