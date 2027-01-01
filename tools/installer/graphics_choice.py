"""Per-PC graphics selection before launch, without changing game content.

The caller owns the launch/session lock. A cancel result is None and must abort
launch. Desktop alternatives are applied for the lifetime of the game process.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import unicodedata

sys.path.insert(0, str(Path(__file__).resolve().parent))
import graphics_profile as graphics
import compatibility as content
import display_settings as display
import strongest_card

FORMAT = 's7-graphics-choice-v1'
CHOICE_FILE = 'LocalData/graphics-choice.json'
MAX_RECORD = 4096
CANCELLED = 10
RESHADE_OPTIONS = ('midsummer_tone', 'enhanced_aa', 'contact_shadows', 'maximum_fx')
VISUAL_ADAPTER_SHA256 = 'be3954590e196e1f205db71af8f81a2ed717083e1fe3045e6e29f16d18594ffe'


def visual_supported(root):
    import gold_graphics
    if gold_graphics.is_gold(root):
        value,_,_=gold_graphics.platform.load(root)
        return value['edition']=='gold'
    import platform_standalone
    return content.digest(graphics._plain(root / graphics.LOADER)) in (VISUAL_ADAPTER_SHA256,
        platform_standalone.HISTORY_PINS.get((True,True)),*platform_standalone.LEGACY_HISTORY_PINS)


def lod_maximum(root):
    import platform_standalone
    import gold_graphics
    gold=gold_graphics.is_gold(root)
    _,adapter=platform_standalone.layout(root,gold=gold)
    adapter=graphics._plain(adapter)
    if not adapter.is_file():return 1
    digest=content.digest(adapter)
    full_detail=(platform_standalone.GOLD,platform_standalone.GOLD_DIRECTORY_CHOICE,platform_standalone.GOLD_ROOM_MAPS,platform_standalone.GOLD_ROOM_LOCK,platform_standalone.GOLD_REBIND,platform_standalone.GOLD_UNBIND_GUARDS,platform_standalone.GOLD_ROOM_GROWTH,platform_standalone.GOLD_COMMAND_RELAY,platform_standalone.GOLD_FAILURE_LINE,platform_standalone.GOLD_ROOM_START,platform_standalone.GOLD_NEXT_ROOM,platform_standalone.GOLD_SAVED_LOBBY,platform_standalone.GOLD_EIGHT_SEATS,platform_standalone.GOLD_SCARCE_GOODS,platform_standalone.GOLD_TURN_START,platform_standalone.GOLD_SAVED_TASKS,platform_standalone.GOLD_SMOOTH_LOD,platform_standalone.GOLD_SAVED_ROOM,platform_standalone.GOLD_OPEN_ROOM,platform_standalone.GOLD_LATE_BIND,platform_standalone.GOLD_ROOM_WAIT,platform_standalone.GOLD_LOBBY_ROOM,platform_standalone.GOLD_ROOM_IPV4,platform_standalone.GOLD_SHADOW_BIAS4,platform_standalone.GOLD_ON12_MODE,platform_standalone.GOLD_AI_READY,platform_standalone.GOLD_SHADOW_BIAS,platform_standalone.GOLD_BACKGROUND_PACING,platform_standalone.GOLD_SAVED_REPLAY,platform_standalone.GOLD_LOBBY_WAIT,platform_standalone.GOLD_MIXED_START,platform_standalone.GOLD_LOD400) if gold else (
        platform_standalone.HISTORY_ROOM_MAPS,platform_standalone.HISTORY_ROOM_LOCK,platform_standalone.HISTORY_REBIND,platform_standalone.HISTORY_UNBIND_GUARDS,platform_standalone.HISTORY_ROOM_GROWTH,platform_standalone.HISTORY_COMMAND_RELAY,platform_standalone.HISTORY_FAILURE_LINE,platform_standalone.HISTORY_ROOM_START,platform_standalone.HISTORY_GUARDED_READ,platform_standalone.HISTORY_SAVED_LOBBY,platform_standalone.HISTORY_EIGHT_SEATS,platform_standalone.HISTORY_SCARCE_GOODS,platform_standalone.HISTORY_SMOOTH_LOD,platform_standalone.HISTORY_SAVED_ROOM,platform_standalone.HISTORY_OPEN_ROOM,platform_standalone.HISTORY_NEXT_ROOM,platform_standalone.HISTORY_LATE_BIND,platform_standalone.HISTORY_LOBBY_ROOM,platform_standalone.HISTORY_ROOM_IPV4,platform_standalone.HISTORY_SHADOW_BIAS4,platform_standalone.HISTORY_ROOM_AI,platform_standalone.HISTORY_SHADOW_BIAS,platform_standalone.HISTORY_FRAME_PUMP,platform_standalone.HISTORY_SAVED_REPLAY,platform_standalone.HISTORY_LOBBY_WAIT,
        platform_standalone.HISTORY_MIXED_START,platform_standalone.HISTORY_LOD400)
    if digest in full_detail:
        return 5
    supported=(platform_standalone.LOD_GOLD,platform_standalone.GOLD_RC409) if gold else (
        platform_standalone.LOD_HISTORY,platform_standalone.HISTORY_RC409)
    return 4 if digest in supported else 1


def detail_level(selected):
    return selected.get('detail_level',int(selected.get('extended_detail',False)))


def _require_visual_support(root, selected):
    if 'native_graphics' in selected:
        import native_graphics_runtime
        native_graphics_runtime.require(root, selected)
    if (detail_level(selected) or any(selected.get(name,False) for name in
            ('detailed_shadows','extended_shadow_range','ultra_shadows'))) and not visual_supported(root):
        raise ValueError('Diese Detailoptionen brauchen den aktualisierten Grafikadapter.')
    if detail_level(selected)>1 and detail_level(selected)>lod_maximum(root):
        raise ValueError('update_required')


def validate_choice(value):
    """Validate local choices; never accept hardware IDs or free-form argv."""
    if (not isinstance(value, dict) or not {'format', 'choice'} <= set(value)
            or not set(value) <= {'format', 'choice', 'simple_menu', 'display', 'anisotropic_filtering',
                                  'extended_detail', 'detail_level', 'link_shadow_range', 'detailed_shadows', 'extended_shadow_range', 'midsummer_tone',
                                  'enhanced_aa', 'contact_shadows', 'ultra_shadows', 'maximum_fx', 'native_graphics', 'on12'}
            or value['format'] != FORMAT):
        raise ValueError('Die gespeicherte Grafikauswahl hat ein unbekanntes Format.')
    if 'simple_menu' in value and type(value['simple_menu']) is not bool:
        raise ValueError('Der einfache Menue-Testmodus muss ein boolescher Wert sein.')
    if 'anisotropic_filtering' in value and type(value['anisotropic_filtering']) is not bool:
        raise ValueError('Die Texturfilterung muss ein boolescher Wert sein.')
    if 'detail_level' in value and (type(value['detail_level']) is not int or value['detail_level'] not in range(6)):
        raise ValueError('Ungueltige Modelldetail-Stufe.')
    for field in ('extended_detail', 'link_shadow_range', 'detailed_shadows', 'extended_shadow_range', 'midsummer_tone', 'enhanced_aa', 'contact_shadows', 'ultra_shadows', 'maximum_fx'):
        if field in value and type(value[field]) is not bool:
            raise ValueError('Die Detailoption muss ein boolescher Wert sein.')
    name = value['choice']
    if name is not None and (not isinstance(name, str) or not name.strip()
            or name != name.strip() or any(unicodedata.category(c).startswith('C') for c in name)
            or len(name.encode('utf-8')) > 256):
        raise ValueError('Die gespeicherte Grafikauswahl ist ungueltig.')
    result = {'format': FORMAT, 'choice': name}
    if 'simple_menu' in value:
        result['simple_menu'] = value['simple_menu']
    if 'anisotropic_filtering' in value:
        result['anisotropic_filtering'] = value['anisotropic_filtering']
    for field in ('extended_detail', 'detail_level', 'link_shadow_range', 'detailed_shadows', 'extended_shadow_range', 'midsummer_tone', 'enhanced_aa', 'contact_shadows', 'ultra_shadows', 'maximum_fx'):
        if field in value:
            result[field] = value[field]
    if 'display' in value:
        result['display'] = display.validate(value['display'])
    if 'native_graphics' in value:
        import native_graphics_settings
        result['native_graphics'] = native_graphics_settings.validate(value['native_graphics'])
    if 'on12' in value:
        # Frame generation and FSR preset of the On12 (experimental) pipeline.
        import on12_pipeline
        result['on12'] = on12_pipeline.validate_settings(value['on12'])
    return result


def _record(raw):
    if not isinstance(raw, bytes) or len(raw) > MAX_RECORD:
        raise ValueError('Die Grafikauswahl ist zu gross oder ungueltig.')
    return validate_choice(graphics._json(raw.decode('utf-8', errors='strict')))


def _read_choice(root):
    path = graphics._plain(root / CHOICE_FILE)
    if not path.exists():
        return {'format': FORMAT, 'choice': None, 'simple_menu': True}
    # Absent simple_menu means the new default (simple main menu); an explicit saved False stays False.
    return {'simple_menu': True, **_record(graphics._read(path, MAX_RECORD))}


def _load_choice(root):
    selected = _read_choice(root)
    _require_visual_support(root, selected)
    return selected


def game_arguments(root, *, renderer='dxvk'):
    """Only fixed flags from the validated local bool, under the session lock.

    The measured low-CPU combination includes VSync. Native VSync follows the
    display refresh and is not a configurable 60 FPS cap. Never consume an
    arbitrary argv list, model name, string bool or inherited environment flag.
    Display flags contain only validated numeric values and fixed mode words.
    Missing/legacy preferences keep the original argument list unchanged and
    do not enumerate displays or write shared Options.ini settings.
    """
    selected = _load_choice(graphics._plain(root))
    arguments = ('-vSynch', '-noMapInMainMenu') if selected.get('simple_menu', True) else ()
    import gold_graphics
    if gold_graphics.is_gold(root) and not selected.get('simple_menu',True):arguments=('-vSynch','-mapInMainMenu')
    if selected.get('display') is not None:
        mode, _ = _renderer(graphics._plain(root), {})
        displays = display.enumerate_displays()
        display.resolve(selected['display'], displays, renderer=mode, gpu=selected['choice'] if renderer=='dxvk' else None)
        arguments += display.game_arguments(selected['display'], displays)
        # Do not race another S7 copy with shared Options.ini preparation.
        graphics.ensure_closed()
        if display.uses_portable_profile(root):display.prepare_windowed(root)
        else:display.prepare_windowed()
    return arguments


def start_window_mode(root, game):
    """Attach only to the launcher's owned child; legacy/windowed are no-ops."""
    root = graphics._plain(root)
    selected = _load_choice(root).get('display')
    if selected is None or selected['mode'] != 'borderless':
        return None
    import window_mode
    _, screen = display.resolve(selected, display.enumerate_displays())
    return window_mode.start(root, game, screen)


def _renderer(root, inherited):
    """Read-only startup checks; never scan every large game archive.

    Backend extension boundary: add a separately verified renderer here and
    its explicit choice-to-environment adapter below. The saved model record
    is backend-independent. Native screen numbers are not GPU selectors.
    """
    import gold_graphics
    if gold_graphics.is_gold(root):
        gold_graphics.checked_root(root)
        return 'dxvk',dict(os.environ if inherited is None else inherited)
    folder = graphics._plain(root / graphics.STATE)
    if folder.exists():
        folder, versions, active = graphics._load_state(root, full_inventory=False)
        if graphics._plain(folder / 'transaction.json').exists():
            raise ValueError('Das Grafikprofil hat eine unvollstaendige Aenderung.')
        graphics._assert_state(root, versions[active])
        if active:
            return 'dxvk', graphics.launch_environment(root, inherited)
    else:
        expected = content.validate(graphics._json(graphics._read(root / graphics.COMPAT, graphics.MAX_JSON)))
        graphics._bundle(root, expected)
        if any(graphics._plain(root / name).exists() for name in (graphics.DLL, graphics.CONF)):
            raise ValueError('Ein unbekannter Grafikrenderer kann nicht zur Kartenauswahl verwendet werden.')
        if any(name.lower() in expected['files'] for name in (graphics.DLL, graphics.CONF)):
            raise ValueError('Die Rendererdateien passen nicht zum Vergleichsmanifest.')
    # Native D3D9 ignores DXVK's filter; never claim a concrete model was applied.
    environment = dict(os.environ if inherited is None else inherited)
    for name in list(environment):
        if name.upper() == 'DXVK_FILTER_DEVICE_NAME':
            del environment[name]
    return 'native', environment


def saved_launch_environment(root, inherited=None, *, renderer='dxvk', renderer_package=None):
    """Prepare saved choices without displaying UI; the caller holds the lock."""
    import gold_graphics
    if gold_graphics.is_gold(root):
        return gold_graphics.launch_environment(root,inherited,renderer=renderer,renderer_package=renderer_package)
    root = graphics._preflight(root)
    selected = _load_choice(root)
    mode, environment = _renderer(root, inherited)
    if mode != 'dxvk':raise ValueError('renderer_unsupported')
    gpu = selected['choice'] if renderer=='dxvk' else None
    environment = graphics.launch_environment(root, environment, device_name=gpu,
        anisotropic_filtering=selected.get('anisotropic_filtering', False),
        extended_detail=selected.get('extended_detail', False))
    output = None
    if selected.get('display') is not None:
        _, output = display.resolve(selected['display'], display.enumerate_displays(), renderer=mode, gpu=gpu)
    environment=visual_environment(selected,environment)
    smaa=selected.get('enhanced_aa',False)
    fallback=False
    if renderer == 'dxvk' and any(selected.get(name,False) for name in RESHADE_OPTIONS):
        import reshade_runtime
        environment,smaa,fallback=launch_managed_effects(root,selected,environment,reshade_runtime)
    elif renderer != 'dxvk':
        environment,smaa,fallback=compatibility_aa(root,renderer,renderer_package,smaa,environment,
                                                    display_adapter=output['adapter'] if output else None)
    _prepare_quality(root,smaa,fallback)
    return automatic_card(selected,environment,renderer=renderer)


def _prepare_quality(root, smaa, fallback=False):
    if smaa or fallback or graphics._plain(root/'LocalData/graphics-quality.json').exists():
        import quality_settings
        quality_settings.prepare(root,smaa=smaa,force_game_aa=fallback)


def automatic_card(selected, environment, *, renderer='dxvk'):
    """Automatic means the strongest card, on whichever display the game opens.

    Only DXVK reads the filter: Windows' own Direct3D 9, also below On12, always
    uses the card that drives the display. An explicit choice is never replaced,
    not even under a variant that does not apply it.
    """
    if selected['choice'] is not None or renderer not in ('dxvk', *graphics.ASYNC_RENDERERS):
        return environment
    return strongest_card.automatic(environment, renderer)


def alternate_environment(root, renderer, inherited):
    environment = {key: value for key,value in inherited.items() if not key.upper().startswith('DXVK_')}
    if renderer in graphics.ASYNC_RENDERERS:
        logs=graphics._plain(root / 'LocalData')
        environment.update(DXVK_ASYNC='1',DXVK_CONFIG=graphics.SHADER_COMPATIBILITY,
                           DXVK_LOG_PATH=str(logs), DXVK_STATE_CACHE_PATH=str(logs),
                           DXVK_SHADER_CACHE_PATH=str(logs))
    return environment


def compatibility_aa(root, renderer, package, requested, inherited, *, display_adapter=None):
    environment=alternate_environment(root,renderer,inherited)
    if not requested or renderer not in graphics.ASYNC_RENDERERS:
        return environment,False,False
    import reshade_runtime
    adapter=reshade_runtime.probe_compatibility_smaa(root,package,renderer) if package else None
    if adapter is None or (display_adapter is not None and adapter.casefold() != display_adapter.casefold()):
        print('SMAA-Grafikpruefung fehlgeschlagen. Spiel-Kantenglaettung aktiv.',flush=True)
        return environment,False,True
    environment['DXVK_FILTER_DEVICE_NAME']=adapter
    environment=reshade_runtime.launch_environment(root,environment,options={'enhanced_aa':True})
    return environment,True,False


def launch_managed_effects(root, selected, environment, runtime):
    smaa=selected.get('enhanced_aa',False)
    issue=runtime.activation_issue(root)
    if issue is not None:
        print(issue,flush=True)
        return environment,False,smaa
    return runtime.launch_environment(root,environment,options=selected),smaa,False


def tone_environment(root, selected, mode, environment):
    if any(selected.get(name, False) for name in RESHADE_OPTIONS):
        if mode != 'dxvk':
            raise ValueError('Das ReShade-Farbprofil braucht Moderne Grafik.')
        import reshade_runtime
        return reshade_runtime.launch_environment(root, environment, options=selected)
    return environment


def visual_environment(selected, inherited):
    """Allowlisted, child-only switches for guarded native render operands."""
    selected = validate_choice(selected)
    result = {name: value for name, value in inherited.items()
              if name.upper() not in ('S7_EXTENDED_DETAIL', 'S7_DETAILED_SHADOWS', 'S7_EXTENDED_SHADOW_RANGE', 'S7_ULTRA_SHADOWS')}
    detail=detail_level(selected)
    if detail:
        result['S7_EXTENDED_DETAIL']=str(detail)
    if selected.get('detailed_shadows', False):
        result['S7_DETAILED_SHADOWS'] = '1'
    shadow_range=detail if selected.get('link_shadow_range',False) else int(selected.get('extended_shadow_range',False))
    if shadow_range:
        result['S7_EXTENDED_SHADOW_RANGE']=str(shadow_range)
    if selected.get('ultra_shadows', False):
        result['S7_ULTRA_SHADOWS'] = '1'
    return result


def save_choice(root, value, *, renderer='dxvk'):
    """The desktop frontend uses the same validator and profile checks as the GUI."""
    import native_graphics_runtime
    native_graphics_runtime.require(root, validate_choice(value), renderer=renderer)
    import gold_graphics
    if gold_graphics.is_gold(root):return gold_graphics.save_choice(root,value,renderer=renderer)
    root = graphics._preflight(root)
    selected = validate_choice(value)
    _require_visual_support(root, selected)
    mode, _ = _renderer(root, {})
    if mode == 'native' and selected['choice'] is not None:
        raise ValueError('Der Standardrenderer waehlt die Grafikkarte automatisch.')
    if selected.get('display') is not None:
        display.resolve(selected['display'], display.enumerate_displays(), renderer=mode,
                        gpu=selected['choice'] if renderer=='dxvk' else None)
    _read_choice(root)  # Unknown/damaged preferences are never overwritten.
    if renderer=='dxvk' and any(selected.get(name, False) for name in RESHADE_OPTIONS):
        if mode != 'dxvk':
            raise ValueError('Das ReShade-Farbprofil braucht Moderne Grafik.')
        import reshade_runtime
        reshade_runtime.prepare(root, options=selected)
    data = graphics._plain(root / 'LocalData'); data.mkdir(exist_ok=True)
    graphics.atomic_write(graphics._plain(root / CHOICE_FILE), graphics.encoded(selected), data)
    return selected


def choose_launch_environment(root, inherited=None):
    """Show one hidden-host GUI per call. Return child env, or None on cancel.

    Call this while holding the launcher's existing session_lock, before
    starting the game (and preferably before starting its local service).
    LocalData/graphics-choice.json and an explicitly selected local ReShade
    runtime may be prepared here. The PowerShell
    dialog receives previous choices and public display metadata, without
    account data or filesystem paths. No global os.environ values are changed.
    """
    root = graphics._preflight(root)
    mode, environment = _renderer(root, inherited)
    if mode != 'dxvk':raise ValueError('renderer_unsupported')
    previous = _read_choice(root)
    try:
        displays = display.enumerate_displays()
    except (OSError, RuntimeError, ValueError):
        displays = []  # GPU/legacy selection remains usable without display data.
    script = graphics._plain(Path(__file__).with_name('Choose-Graphics.ps1'))
    if not script.is_file():
        raise ValueError('Der grafische Auswahldialog fehlt.')
    result = subprocess.run(
        ['powershell.exe', '-NoLogo', '-NoProfile', '-NonInteractive', '-STA',
         '-WindowStyle', 'Hidden', '-File', str(script),
         *(['-VisualDetailAvailable'] if visual_supported(root) else []),
         *(['-MidsummerToneAvailable'] if (root/'Launcher/reshade_runtime.py').is_file()
           and (root/'Launcher/WePlay-Midsummer.fx').is_file() else []), '-RendererMode', mode],
        input=graphics.encoded({'previous': previous, 'displays': displays[:2]}), capture_output=True,
        creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode == CANCELLED:
        return None
    if result.returncode != 0:
        raise ValueError('Der Grafikauswahldialog konnte nicht abgeschlossen werden.')
    selected = _record(result.stdout)
    _require_visual_support(root, selected)
    effect_issue = None
    if any(selected.get(name, False) for name in RESHADE_OPTIONS):
        if mode != 'dxvk':
            raise ValueError('Das ReShade-Farbprofil braucht Moderne Grafik.')
        if selected.get('display') is not None:
            display.resolve(selected['display'], display.enumerate_displays(), renderer=mode, gpu=selected['choice'])
        import reshade_runtime
        effect_issue = reshade_runtime.activation_issue(root)
        if effect_issue is None:
            reshade_runtime.prepare(root, options=selected)
    current_mode, environment = _renderer(root, inherited)
    if current_mode != mode:
        raise ValueError('Das Grafikprofil wurde waehrend des Dialogs veraendert.')
    environment = graphics.launch_environment(root, environment, device_name=selected['choice'],
        anisotropic_filtering=selected.get('anisotropic_filtering', False),
        extended_detail=selected.get('extended_detail', False))
    if selected.get('display') is not None:
        display.resolve(selected['display'], display.enumerate_displays(),
                        renderer=mode, gpu=selected['choice'])
    data = graphics._plain(root / 'LocalData')
    data.mkdir(exist_ok=True)
    target = graphics._plain(root / CHOICE_FILE)
    # Recheck its saved record before replacement. A changed unknown file is
    # not adopted while the user has the dialog open.
    if _read_choice(root) != previous:
        raise ValueError('Die Grafikauswahl wurde waehrend des Dialogs veraendert.')
    smaa = selected.get('enhanced_aa',False)
    if effect_issue is not None:
        print(effect_issue,flush=True)
    _prepare_quality(root,smaa and effect_issue is None,smaa and effect_issue is not None)
    graphics.atomic_write(target, graphics.encoded(selected), data)
    environment = automatic_card(selected, visual_environment(selected, environment))
    return environment if effect_issue is not None else tone_environment(root, selected, mode, environment)
