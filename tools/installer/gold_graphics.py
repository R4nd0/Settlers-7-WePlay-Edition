"""Gold layout adapter for common History choices, excluding defective Maximum."""
import importlib.util
import os
from pathlib import Path

import graphics_profile as graphics
import graphics_choice as choice
import platform_standalone as platform

EXE = 'Data/Base/_Dbg/Bin/Release/Settlers7R.exe'
INTERFACE = 'Data/Base/BBA/Interface.bba'
INTERFACE_SHA256 = '9f8e4c7a4d26732dccff437df09028656c7dd198bc1ce065e243016fd560f928'
MIXED_INTERFACE_SHA256 = 'f5dd344b49e6000f1647db7ff143329a519e7ec00f8ac3596286c39597b88c35'
OPTIONS = choice.RESHADE_OPTIONS


def is_gold(root):
    return graphics._plain(Path(root)/EXE).is_file() or graphics._plain(Path(root)/'gold-install.json').exists()


def checked_root(root):
    root=graphics._plain(root)
    value,exe,_=platform.load(root)
    if value['edition']!='gold':raise ValueError('gold_graphics_invalid')
    record=graphics._json(graphics._read(root/'gold-install.json',graphics.MAX_JSON))
    mixed_room=record.get('mixed_room',False)
    if (record.get('format')!='weplay-gold-install-v1' or record.get('multiplayer') is not False
            or record.get('platform_independent') is not True or not isinstance(record.get('files'),dict)
            or type(mixed_room) is not bool or (root/'PREPARATION-INCOMPLETE.txt').exists()):
        raise ValueError('gold_graphics_invalid')
    interface=MIXED_INTERFACE_SHA256 if mixed_room else INTERFACE_SHA256
    if record.get('weplay_ais',False) is True:
        # The WePlay AI pack changes the menu archive (tools/ai-modding/ai-pack-pins.json).
        import json
        pins=json.loads(graphics._plain(Path(__file__).resolve().parents[1]/'ai-modding/ai-pack-pins.json').read_text(encoding='utf-8'))
        interface=next(iter(pins['editions']['gold']['interface'].values()))
    expected={INTERFACE:interface,
              EXE:'76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab',
              exe.with_name('d3d9.dll').relative_to(root).as_posix():graphics.DXVK_SHA256}
    for name,digest in expected.items():
        if record['files'].get(name)!=digest or graphics.content.digest(graphics._plain(root/name))!=digest:
            raise ValueError('gold_graphics_invalid')
    return root


def validate(root,selected):
    selected=choice.validate_choice(selected)
    if selected.get('maximum_fx',False):
        raise ValueError('gold_maximum_unavailable')
    return selected


def runtime(root,selected):
    validate(root,selected)
    spec=importlib.util.spec_from_file_location('weplay_gold_reshade',Path(__file__).with_name('reshade_runtime.py'))
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    module.FOLDER='LocalData/ReShade-Gold-Visual-v2'
    # Even a non-Maximum Gold profile must never use History's clock/layout.
    module.CLOCK_FILE='Launcher/WePlayGoldAtmosphere.addon32'
    module.CLOCK_SHA256='60e8f3d4acaf5240b9c034c843c9bbc33954bf629c6c01b70388de3318a1d4fe'
    return module


def prepare_effects(root,selected,**kwargs):
    root=checked_root(root);selected=validate(root,selected)
    if any(selected.get(n,False) for n in OPTIONS):return runtime(root,selected).prepare(root,options=selected,**kwargs)


def save_choice(root,selected,*,renderer='dxvk'):
    root=checked_root(root);selected=validate(root,selected)
    import native_graphics_runtime
    native_graphics_runtime.require(root,selected,renderer=renderer)
    choice._require_visual_support(root,selected)
    if selected.get('display') is not None:
        import display_settings as display
        display.resolve(selected['display'],display.enumerate_displays(),renderer='dxvk',
                        gpu=selected['choice'] if renderer=='dxvk' else None)
    choice._read_choice(root)
    if renderer=='dxvk':prepare_effects(root,selected)
    data=graphics._plain(root/'LocalData');data.mkdir(exist_ok=True)
    graphics.atomic_write(data/'graphics-choice.json',graphics.encoded(selected),data)
    return selected


def launch_environment(root,inherited=None,*,renderer='dxvk',renderer_package=None):
    root=checked_root(root);selected=validate(root,choice._load_choice(root))
    environment=dict(os.environ if inherited is None else inherited)
    environment={k:v for k,v in environment.items() if not k.upper().startswith(('DXVK_','S7_','WEPLAY_'))}
    environment=choice.visual_environment(selected,environment)
    logs=graphics._plain(root/'LocalData')
    environment.update(DXVK_LOG_PATH=str(logs),DXVK_SHADER_CACHE_PATH=str(logs),DXVK_STATE_CACHE_PATH=str(logs))
    smaa=selected.get('enhanced_aa',False)
    fallback=False
    if renderer == 'dxvk':
        if any(selected.get(n,False) for n in OPTIONS):
            environment,smaa,fallback=choice.launch_managed_effects(root,selected,environment,runtime(root,selected))
    else:
        display_adapter = None
        if smaa and renderer in graphics.ASYNC_RENDERERS and selected.get('display') is not None:
            import display_settings as display
            _, output = display.resolve(selected['display'], display.enumerate_displays())
            display_adapter = output['adapter']
        environment,smaa,fallback=choice.compatibility_aa(root,renderer,renderer_package,smaa,environment,
                                                           display_adapter=display_adapter)
    import quality_settings as quality
    quality.prepare(root,smaa=smaa,force_game_aa=fallback)
    return choice.automatic_card(selected,environment,renderer=renderer)


def launch_options(root):
    selected=validate(root,choice._load_choice(root))
    # platform_standalone.launch sets the name from here; an identity filter of
    # launch_environment stays in the environment beside it.
    device=selected['choice'] or choice.automatic_card(selected,{}).get('DXVK_FILTER_DEVICE_NAME')
    return dict(device_name=device,anisotropic_filtering=selected.get('anisotropic_filtering',False))
