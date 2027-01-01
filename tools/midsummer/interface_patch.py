"""Add the local Mittsommer weather choice to the verified NEO interface."""
import hashlib
import importlib.util
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'lan'))
from bba import Archive

spec = importlib.util.spec_from_file_location('midsummer_decoder', HERE.parent / 'multiplayer-resume/interface_patch.py')
decoder = importlib.util.module_from_spec(spec)
spec.loader.exec_module(decoder)
SOURCES = ('a840132b8d5d5177ef8c38e68d10afe980b1a0fef7be7fd46519c05f3088ac53',
           '655b3f090dfd0db7dda5a283526e1315c074375f061c5c2e0af79405b169aa45',
           'd2530f6f5b1ade7a3f3acd21ff84568267dc69652ad2d71922c33e99972e57d8',
           # After the NEO step with the in-game list script that takes a room late (session_list.lua).
           '60d2c506a2caddd6b0d6d71eddb8955bffcdb14338fec76717ffb4b0d2f5c43c',
           # ... with the list script that opens the WePlay Online panel and skips the launcher's status line.
           '4c2d2f9c01a937fc2a35cd8ac27e6f81de7c8e1c5ca68b5fac18eed9cb5e9018',
           # ... with the lobby that binds guests before START and shows a room end as a line (lobby_ui.lua).
           '1808be5886ef3633482d685c37ce56887d967f502560220ab0938e87b35a63ca',
           # ... with the room and NEO-Logistics status as lines in the lobby chat (lobby_ui.lua).
           'dea36810ecd1d1f58afdd13f614063bc690afb721f468d1712d427ffeca4f4d5',
           # ... with the LAN start that keeps the game's own multiplayer entry (session_list.lua).
           '657a8338675c1d252080774390bbd534469fce200fef97ee808a531beeb0c28b',
           # ... with the rotation centres beyond 3276 pixels, the open room's options and its saves (rc4.20-dev.1).
           '06e58ba1f8fafb4763cc6a2611f57e4184d0aff2528545b06a4aa632018eac39',
           # ... with the list and lobby texts after the review and the seats of a saved game.
           'fae0edba11f3c761ea92aae7f54e5c3ca36bbe31a3043970f70df7cf0d46028a',
           'faacc584da776831cd1343ef80357c3e1b7973122dadf7f0d3a1650d01c47eb5',
           '76f55883a4ca02bd9c67d100e1a7fd2cc3d765226db731a17cb04c77b408c092')


def camera_preferences(raw):
    """Preserve DOF choices around the six verified stage-camera transitions."""
    source, body, offsets = decoder.decoded_view(raw)
    call = 'e["GFX"]["ToggleDepthOfField"]('
    if body.count(call) != 6:
        raise ValueError('Depth-of-field camera anchor mismatch')
    # Replace only call expressions, retaining the original camera code/decoder.
    positions = [i for i in range(len(body)) if body.startswith(call, i)]
    for at in reversed(positions):
        source = source[:offsets[at]] + 'weplayCameraDepthOfField(' + source[offsets[at + len(call)]:]
    helper = '\nlocal weplayCameraDepthOfField=(function(...)\n' + (
        HERE / 'camera_preferences.lua').read_text(encoding='utf-8') + '\nend)(e);\n'
    return (source[:offsets[0]] + helper + source[offsets[0]:]).encode('utf-8')


def build(raw):
    if hashlib.sha256(raw).hexdigest() not in SOURCES:
        raise ValueError('Mittsommer requires the verified NEO interface')
    archive = Archive(raw)
    changes = {}
    def change(name, before, after):
        source, body, offsets = decoder.decoded_view(changes.get(name, archive.read(name)))
        if body.count(before) != 1:
            raise ValueError('Mittsommer interface anchor mismatch: ' + name)
        at = body.index(before)
        changes[name] = (source[:offsets[at]] + after + source[offsets[at + len(before)]:]).encode('utf-8')
    member = 'Script/local/menu/panel/menu/options/settings.lua'
    change(member, '["dayNightCycle"]=4,}', '["dayNightCycle"]=4,["midsummer"]=5,}')
    anchor = 'l["weatherNumberDropdownList"]["setSelectedIndex"](o["gameplayOptions"][i["id"]["weather"]])'
    change(member, anchor,
        'l["weatherNumberDropdownList"]["addItem"]({["text"]={"Mittsommer / Midsummer",true},["data"]=r["weatherModes"]["midsummer"]})' + anchor)
    change('Script/local/menu/tutorial.lua', 'e["weather"]["create"]()e["head"]=',
        'e["weather"]["create"]();(function(...)\n' + (HERE / 'runtime.lua').read_text(encoding='utf-8') + '\nend)(e,o,r);e["head"]=')
    camera = 'Script/local/stage/camera.lua'
    changes[camera] = camera_preferences(archive.read(camera))
    return archive.replace(changes)
