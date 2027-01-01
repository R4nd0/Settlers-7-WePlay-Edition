"""Build the default isolated Gold/Ubisoft/Steam desktop package from pinned inputs."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import quote

REPO=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(REPO/'tools/installer'))
import build_package
import compatibility as content
import install

RELEASE_GUIDE = REPO/'docs/RC4.23-DEV.4-RELEASE-NOTES.md'
RELEASE_TAG = 'rc4.23-dev.4'
UPDATE_SEQUENCE = 94
UPDATE_CHANNEL = 'preview'
# Version of NEO logistics in History-only rooms: NeoWireVersion in native/neo_logistics_wire.inc (NEO7).
NEO_WIRE_REVISION = 7


def public_document(source,*,revision=None):
    """Packaged documents link to versioned sources, not absent local folders."""
    source = Path(source)
    if revision is None:revision=RELEASE_TAG
    elif not isinstance(revision,str) or not re.fullmatch('[0-9a-f]{40}',revision):
        raise ValueError('Use the exact source commit for new packaged documents')
    def link(match):
        path, separator, fragment = match[1].partition('#')
        target = (source.parent / path).resolve()
        if not target.is_relative_to(REPO.resolve()) or not target.is_file():
            raise ValueError('Missing public document target: ' + match[1])
        relative = target.relative_to(REPO.resolve()).as_posix()
        return '](https://github.com/R4nd0/Settlers-7-WePlay-Edition/blob/' + revision + '/' + quote(relative) + (separator + fragment if separator else '') + ')'
    return re.sub(r'\]\((?!https?://|#)([^)]+)\)', link, source.read_text(encoding='utf-8'))


def copy_documents(app,*,platform_independent=False):
    guide=RELEASE_GUIDE
    revision=subprocess.check_output(['git','rev-parse','HEAD'],cwd=REPO,text=True).strip() if platform_independent else None
    for original, destination in ((guide,'LIESMICH.txt'),
            (guide,'RELEASE-NOTES.md'),(guide,'README.md'),
            (REPO/'CREDITS.md','CREDITS.md'),(REPO/'docs/DISCORD-INTEGRATION.md','DISCORD-INTEGRATION.md')):
        (app/destination).write_text(public_document(original,revision=revision),encoding='utf-8',newline='\n')
    shutil.copyfile(REPO/'LICENSE',app/'LICENSE')


def update_board_catalog(package, manifest):
    previous_archive = manifest.get('patched_archive_sha256')
    if not manifest.get('crossplay_mixed') or previous_archive not in (
            install.BOARD_RECOVERY_SOURCE, install.BOARD_RECOVERY_LEGACY_ARCHIVE):
        return
    import crossplay_content
    path = package / crossplay_content.PACKAGE_CATALOG
    catalog = crossplay_content.read(path)
    if catalog.digest.hex() not in crossplay_content.APPROVED_DIGESTS:
        raise ValueError('crossplay_catalog_unapproved')
    data = json.loads(catalog.canonical)
    for profile in data['editions'][1:]:
        rows = [row for row in profile['files'] if row['id'] == 'Base/BBA/Interface.bba']
        if len(rows) != 1 or rows[0]['sha256'] != previous_archive:
            raise ValueError('crossplay_content_changed')
        rows[0]['sha256'] = install.BOARD_RECOVERY_ARCHIVE
    raw = json.dumps(data, ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('utf-8')
    if crossplay_content.Catalog(raw).digest.hex() not in crossplay_content.APPROVED_DIGESTS:
        raise ValueError('crossplay_catalog_unapproved')
    # Gold launchers also validate the shared catalog. An incrementally
    # refreshed stage can still have the previous validator in its Gold bundle.
    gold = package / 'Payload/Gold'
    gold_manifest_path = gold / 'package.json'
    gold_manifest = json.loads(gold_manifest_path.read_bytes())
    name = 'Tools/gold/crossplay_content.py'
    validator = gold / name
    source = REPO / 'tools/installer/crossplay_content.py'
    if gold_manifest['files'][name] != content.digest(validator):
        raise ValueError('crossplay_content_changed')
    digest = content.digest(source)
    if gold_manifest['files'][name] != digest:
        shutil.copyfile(source, validator)
        gold_manifest['files'][name] = digest
        gold_manifest_path.write_text(json.dumps(gold_manifest, indent=2) + '\n', encoding='utf-8')
    path.write_bytes(raw)
    manifest['patched_archive_sha256'] = install.BOARD_RECOVERY_ARCHIVE


def build(stage,output,desktop_publish,dotnet,probe,compiler,*,base_package=None,service=None,adapter=None,python_zip=None,dxvk_dll=None,dxvk_license=None,memory_scanner=None,easytier_runtime=None,easytier_source=None,windows_helpers=None,update_sequence=UPDATE_SEQUENCE,update_channel=UPDATE_CHANNEL,game_directory=False,neo_logistics=False,midsummer_profile=False,atmosphere_addon=None,quiet_reshade=None,platform_runtime=None,gold_package=None,gold_adapter=None,crossplay_catalog=None,alternate_renderers=None):
    stage,output,desktop_publish,dotnet,probe,compiler=map(content.plain,(stage,output,desktop_publish,dotnet,probe,compiler))
    if stage.exists() or not stage.parent.is_dir():raise ValueError('Use a new stage directory')
    if not stage.is_relative_to(REPO/'work'):raise ValueError('Stage must be inside work')
    if not output.is_relative_to(REPO/'outputs'):raise ValueError('Preview output must be inside outputs')
    if easytier_runtime is not None and easytier_source is None:raise ValueError('Corresponding EasyTier source is required')
    if type(update_sequence) is not int or not 1<=update_sequence<=2147483647:raise ValueError('Invalid update sequence')
    if update_channel not in ('stable','preview'):raise ValueError('Invalid update channel')
    if not compiler.is_file() or not probe.is_file():raise ValueError('Build tools missing')
    if not (desktop_publish/'S7Launcher.exe').is_file():raise ValueError('Desktop app publish is missing')
    old=content.plain(base_package or REPO/'work/release-inputs/S7-AutoLAN-Testpaket-2026-10-28-r3')
    import platform_standalone,gold_support,release_policy
    # A missing input is a build error, never permission to ship a platform-linked
    # main package. Subsequent builds inherit both runtimes from the last package.
    platform_runtime=platform_standalone.payload(platform_runtime or old/'Payload/Platform')
    gold_package=content.plain(gold_package or old/'Payload/Gold')
    gold_support.verify_source_package(gold_package,source_root=REPO)
    gold_adapter=gold_support.adapter_input(gold_package,gold_adapter)
    catalog=None
    if crossplay_catalog is not None:
        import crossplay_content
        catalog=crossplay_content.read(crossplay_catalog)
        if catalog.digest.hex() not in crossplay_content.APPROVED_DIGESTS:
            raise ValueError('crossplay_catalog_unapproved')
        mixed_history=(build_package.MIXED_MIDSUMMER_ARCHIVE_SHA256 if midsummer_profile
                       else build_package.MIXED_DIRECTORY_ARCHIVE_SHA256)
        mixed_gold=gold_support.module(gold_package,source_root=REPO).gold.MIXED_MENU_SHA256
        gold_files,ubisoft_files,steam_files=map(dict,catalog.profiles)
        catalog_history = ubisoft_files.get('Base/BBA/Interface.bba')
        if midsummer_profile and catalog_history in (install.BOARD_RECOVERY_LEGACY_ARCHIVE,
                                                     install.BOARD_RECOVERY_ARCHIVE):
            mixed_history = catalog_history
        if (gold_files.get('Data/Base/BBA/Interface.bba')!=mixed_gold
                or any(profile.get('Base/BBA/Interface.bba')!=mixed_history
                       for profile in (ubisoft_files,steam_files))):
            raise ValueError('crossplay_content_changed')
    stage.mkdir();output.mkdir(parents=True,exist_ok=True)
    app=stage/'App';app.mkdir()
    for path in desktop_publish.iterdir():
        content.plain(path)
        if path.is_file() and path.suffix in ('.exe','.dll','.json'):shutil.copyfile(path,app/path.name)
    version='10.0.15'
    runtime=app/'DesktopRuntime';runtime.mkdir()
    for name in ('dotnet.exe','LICENSE.txt','ThirdPartyNotices.txt'):shutil.copyfile(dotnet/name,runtime/name)
    for relative in ('host/fxr/'+version,'shared/Microsoft.NETCore.App/'+version,'shared/Microsoft.WindowsDesktop.App/'+version):
        shutil.copytree(dotnet/relative,runtime/relative)
    # The base supplies previously verified runtime/server inputs, not the new
    # feature contract. Its historical adapter may have a different valid pin.
    previous=json.loads((old/'package.json').read_text(encoding='utf-8'))
    if previous.get('format')!=install.FORMAT or content.inventory(old,('Payload','Runtime','Tools'))!=previous.get('files'):
        raise ValueError('Base package inventory does not match its manifest')
    build_package.build(adapter or old/'Payload/uplay_r1_loader.dll',service or old/'Payload/Server',dotnet,
        python_zip or REPO/'work/installer-runtime/python-3.14.10-embed-amd64.zip',app/'Package',
        dxvk_dll=dxvk_dll or REPO/'work/dxvk-3.1.1-x32/d3d9.dll',
        dxvk_license=dxvk_license or REPO/'work/dxvk-3.1.1-x32/LICENSE',graphics_probe=probe,
        memory_scanner=memory_scanner or old/'Tools/d3d11/memory_scan.dll',
        easytier_runtime=easytier_runtime,windows_helpers=windows_helpers,game_directory=game_directory,neo_logistics=neo_logistics,midsummer_profile=midsummer_profile,atmosphere_addon=atmosphere_addon,quiet_reshade=quiet_reshade,platform_runtime=platform_runtime)
    gold_support.bundle(gold_package,app/'Package'/gold_support.FOLDER,source_root=REPO,
                        quiet_reshade=quiet_reshade,adapter=gold_adapter,mixed_room=catalog is not None,
                        platform_runtime=platform_runtime)
    package_record=json.loads((app/'Package/package.json').read_text(encoding='utf-8'))
    package_record.update(main_package=True,gold_standalone=True,platform_isolation=release_policy.CONTRACT)
    if alternate_renderers is not None:
        build_package.bundle_alternate_renderers(app/'Package',alternate_renderers)
        package_record['alternate_renderers']=True
        if midsummer_profile:
            probe_capability=subprocess.run([str(probe),'--capabilities'],capture_output=True,timeout=10)
            if probe_capability.returncode==0 and probe_capability.stdout.strip()==b's7-render-probe-smaa-v1':
                package_record['compat_smaa_probe']=True
    if catalog is not None:
        target=app/'Package'/crossplay_content.PACKAGE_CATALOG
        target.parent.mkdir(parents=True);target.write_bytes(catalog.canonical)
        package_record['crossplay_mixed']=True
        package_record['patched_archive_sha256']=mixed_history
        update_board_catalog(app/'Package', package_record)
    package_record['files']=content.inventory(app/'Package',('Payload','Runtime','Tools'))
    (app/'Package/package.json').write_text(json.dumps(package_record,indent=2)+'\n',encoding='utf-8')
    install.package_manifest(app/'Package')
    # CMDs are private development entrypoints, never part of the new user flow.
    # They are not removed from old packages or installed game copies.
    for path in (app/'Package').glob('*.cmd'):path.unlink()
    for name in ('LIESMICH.txt','START-HIER.txt'):(app/'Package'/name).unlink(missing_ok=True)
    copy_documents(app,platform_independent=platform_runtime is not None)
    if easytier_runtime is not None:
        sys.path.insert(0,str(REPO/'tools/easytier'))
        import source_bundle
        sources=app/'Source';sources.mkdir()
        source_bundle.build(easytier_source,sources/'EasyTier-corresponding-source.zip')
        shutil.copyfile(sources/'EasyTier-corresponding-source.zip',output/'EasyTier-corresponding-source.zip')
    release={'format':'s7-desktop-release-v1','release':'RC4.13 History board recovery','network_revision':9,'game_bits':32,
             'version':RELEASE_TAG,'display_version':RELEASE_TAG,'update_sequence':update_sequence,'update_channel':update_channel,'midsummer_profile':midsummer_profile,
             'platform_isolation':release_policy.CONTRACT,'gold_standalone':True,'main_package':True,
             'neo_logistics':neo_logistics,'neo_wire_revision':NEO_WIRE_REVISION if neo_logistics else None,'platform_independent':platform_runtime is not None,
             'internet_transport':'EasyTier 2.6.4-weplay-npcap-free-acl1' if easytier_runtime is not None else None,
             'internet_gameplay_verified':False,
             'project':'Settlers-7-WePlay-Edition',
             'source_repository':'https://github.com/R4nd0/Settlers-7-WePlay-Edition',
             **source_state(),
             'package_id':content.fingerprint(install.package_manifest(app/'Package')['files']),
             'probe_sha256':content.digest(probe),'compiler':'Inno Setup 7.1.1 x64','authenticode_signed':False}
    (app/'desktop-release.json').write_text(json.dumps(release,indent=2)+'\n',encoding='utf-8')
    compile_setup(app,output,compiler)
    return app


def weplay_ais_catalog(raw):
    """Crossplay catalog bytes with every edition's archives after the WePlay AI pack.

    Rows whose digest is a pinned input (tools/ai-modding/ai-pack-pins.json)
    become the pinned output; any other archive row is refused. The result is
    a new catalog digest, which a release admits only after the three-edition
    gameplay acceptance (crossplay_content.APPROVED_DIGESTS).
    """
    import crossplay_content
    pins = json.loads((REPO / 'tools/ai-modding/ai-pack-pins.json').read_text(encoding='utf-8'))
    mapping = {}
    for edition in pins['editions'].values():
        for kind in ('interface', 'shr', 'videos'):
            mapping.update(edition[kind])
    data = json.loads(raw)
    changed = 0
    for profile in data['editions']:
        for row in profile['files']:
            if row['id'].lower().endswith(('/interface.bba', '/shr.bba', '/videos3.bba')):
                if row['sha256'] not in mapping:
                    raise ValueError('weplay_ais_catalog_source_changed: ' + row['id'])
                row['sha256'] = mapping[row['sha256']]
                changed += 1
    if changed != 3 * len(data['editions']):
        raise ValueError('weplay_ais_catalog_rows')
    canonical = json.dumps(data, ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('utf-8')
    return canonical, crossplay_content.Catalog(canonical).digest.hex()


def enable_weplay_ais(package):
    """Add the WePlay AI pack to a staged History package (Gold: gold_support.bundle(weplay_ais=True)).

    Copies the builder sources, AI modules, pins and portraits into Tools,
    sets the weplay_ais flag and the Interface.bba digest after the pack, and
    rewrites the crossplay catalog. Returns the new catalog digest.
    """
    import crossplay_content
    package = Path(package)
    manifest = json.loads((package / 'package.json').read_bytes())
    pins = json.loads((REPO / 'tools/ai-modding/ai-pack-pins.json').read_text(encoding='utf-8'))['editions']['history']
    if manifest.get('patched_archive_sha256') not in pins['interface']:
        raise ValueError('weplay_ais_package_source_changed')
    for name in install.WEPLAY_AI_PACKAGE_TOOLS:
        source = (REPO / 'assets/modding' / Path(name).name if name.startswith('ai-modding/portraits/')
                  else REPO / 'tools' / name)
        target = package / 'Tools' / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)
    manifest['weplay_ais'] = True
    manifest['patched_archive_sha256'] = pins['interface'][manifest['patched_archive_sha256']]
    path = package / crossplay_content.PACKAGE_CATALOG
    canonical, digest = weplay_ais_catalog(path.read_bytes())
    path.write_bytes(canonical)
    manifest['files'] = content.inventory(package, ('Payload', 'Runtime', 'Tools'))
    (package / 'package.json').write_text(json.dumps(manifest, indent=2) + chr(10), encoding='utf-8')
    return digest


# NEO feature masks of published packages; their catalog is carried over with the current mask.
PREVIOUS_NEO_FEATURES = (19, 51)


def update_interface_chain(package):
    """Carry a recomputed History Interface.bba pin chain into an incrementally staged package.

    A refreshed stage keeps the base package's patched_archive_sha256 and
    catalog rows. When a Lua patch changes the board-recovery archive
    (install.BOARD_RECOVERY_ARCHIVE), the AI pack output changes too; an
    installer from such a stage refuses every History copy
    (ai_pack_source_changed, field: rc4.17-dev.2 lab). Rewrites the package
    pin and the History catalog rows from the previous AI pack output to the
    current one and returns the new catalog digest, or None if unchanged.

    When the AI pack itself changed (new strategies or lobby texts, rc4.18-dev.1),
    every pinned output changes for the same inputs: the base package's own
    ai-pack-pins.json (still in its Tools before refresh_stage) maps each old
    output to the new output of the same input, for the Gold and History
    Interface.bba and Shr.bba rows of the catalog.

    A new NEO rule (crossplay_content.NEO_FEATURES) also gives a new catalog.
    """
    import crossplay_content
    package = Path(package)
    manifest = json.loads((package / 'package.json').read_bytes())
    previous = manifest.get('patched_archive_sha256')
    if not manifest.get('weplay_ais') or not manifest.get('crossplay_mixed'):
        return None
    all_pins = json.loads((REPO / 'tools/ai-modding/ai-pack-pins.json').read_text(encoding='utf-8'))['editions']
    pins = all_pins['history']
    current = pins['interface'].get(install.BOARD_RECOVERY_ARCHIVE)
    if current is None:
        raise ValueError('weplay_ais_pins_missing_board_recovery')
    # A base package without the new maps lists the original Videos3.bba.
    renamed = {old: new for edition in all_pins.values() for old, new in edition['videos'].items()}
    base_pins = package / 'Tools/ai-modding/ai-pack-pins.json'
    if base_pins.is_file():
        old_pins = json.loads(base_pins.read_text(encoding='utf-8'))['editions']
        for edition, kinds in old_pins.items():
            for kind in ('interface', 'shr', 'videos'):
                for source, old in kinds.get(kind, {}).items():
                    new = all_pins[edition][kind].get(source)
                    if new is not None and new != old:
                        renamed[old] = new
            # Gold ships one interface pair; when its input moved (new mixed menu), the first old output maps to the first new one.
            if edition == 'gold':
                for kind in ('interface', 'shr'):
                    old_first = next(iter(kinds[kind].values()))
                    new_first = next(iter(all_pins[edition][kind].values()))
                    if old_first != new_first:
                        renamed[old_first] = new_first
        # The same for History: the menu of the base package, listed in its own pins, becomes the current one.
        if previous in old_pins['history']['interface'].values():
            renamed.setdefault(previous, current)
    path = package / crossplay_content.PACKAGE_CATALOG
    data = json.loads(path.read_bytes().decode('utf-8'), object_pairs_hook=crossplay_content.unique)
    features = data.get('neo_features')
    if features != crossplay_content.NEO_FEATURES:
        if features not in PREVIOUS_NEO_FEATURES:
            raise ValueError('crossplay_catalog_invalid')
        data['neo_features'] = crossplay_content.NEO_FEATURES
    elif previous == current and not any(row['sha256'] in renamed for profile in data['editions'] for row in profile['files']):
        return None
    if previous != current and previous not in pins['interface'].values() and renamed.get(previous) != current:
        raise ValueError('weplay_ais_package_source_changed')
    for profile in data['editions'][1:]:
        rows = [row for row in profile['files'] if row['id'] == 'Base/BBA/Interface.bba']
        if len(rows) != 1 or rows[0]['sha256'] != previous:
            raise ValueError('crossplay_content_changed')
        rows[0]['sha256'] = current
    for profile in data['editions']:
        for row in profile['files']:
            if row['id'].casefold().endswith(('/shr.bba', '/videos3.bba')) or row['id'] == 'Data/Base/BBA/Interface.bba':
                row['sha256'] = renamed.get(row['sha256'], row['sha256'])
    canonical = json.dumps(data, ensure_ascii=True, sort_keys=True, separators=(',', ':')).encode('utf-8')
    path.write_bytes(canonical)
    manifest['patched_archive_sha256'] = current
    manifest['files'] = content.inventory(package, ('Payload', 'Runtime', 'Tools'))
    (package / 'package.json').write_text(json.dumps(manifest, indent=2) + chr(10), encoding='utf-8')
    return crossplay_content.Catalog(canonical).digest.hex()


def source_state():
    return {
        'source_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=REPO,text=True).strip(),
        'source_tree_dirty':bool(subprocess.check_output(['git','status','--porcelain'],cwd=REPO,text=True).strip()),
    }


def compile_setup(app,output,compiler):
    import release_policy
    app,output=map(content.plain,(app,output))
    if output.is_relative_to(app):
        raise ValueError('Setup output must be outside the application stage')
    if any((app/name).exists() for name in ('State','Instances','LocalData','Game','Backup')):
        raise ValueError('Private machine/game data must never be included in Setup')
    package=install.package_manifest(app/'Package')
    release=json.loads(content.plain(app/'desktop-release.json').read_text(encoding='utf-8'))
    if (not isinstance(release,dict) or release.get('format')!='s7-desktop-release-v1'
            or release.get('package_id')!=content.fingerprint(package['files'])):
        raise ValueError('Stage metadata package identity does not match the verified payload')
    missing=build_package.missing_modules(app/'Package')
    if missing:raise ValueError('The package lacks modules its tools import: '+json.dumps(missing))
    script=(REPO/'tools/desktop/Setup.iss').read_text(encoding='utf-8-sig')
    shown=re.search(r'^#define WePlayDisplayVersion "([^"]+)"',script,re.MULTILINE)
    if shown is None or release.get('version')!=shown[1]:
        raise ValueError('Setup.iss and the stage name different versions')
    output.mkdir(parents=True,exist_ok=True)
    # A successful compiler exit is insufficient when an older Setup.exe is
    # already present. Require a new artifact from this separate invocation.
    with tempfile.TemporaryDirectory(prefix='setup-compile-',dir=output) as folder:
        candidate=Path(folder)
        result=subprocess.run([str(compiler),'/Qp','/DStage='+str(app),'/DOutput='+str(candidate),
                               str(REPO/'tools/desktop/Setup.iss')],cwd=REPO,capture_output=True,text=True)
        if result.returncode:raise RuntimeError(result.stdout+'\n'+result.stderr)
        setup=content.plain(candidate/'Setup.exe')
        if not setup.is_file():raise RuntimeError('Setup compiler produced no installer')
        sha256=content.digest(setup);size=setup.stat().st_size
        proof={'format':'weplay-main-package-release-v1','platform_isolation':release_policy.CONTRACT,
               'setup_sha256':sha256,'setup_bytes':size,'source_commit':release['source_commit'],
               # What the installed launcher will call itself. Signing compares this with the manifest.
               'version':release['version'],'update_sequence':release['update_sequence'],
               'update_channel':release['update_channel'],
               'package_id':release['package_id'],'source_tree_dirty':release['source_tree_dirty'],
               'crossplay_mixed':package.get('crossplay_mixed',False)}
        (candidate/'Setup.release.json').write_text(json.dumps(proof,indent=2)+'\n',encoding='utf-8')
        (candidate/'Setup.exe.sha256').write_text(sha256+'  Setup.exe\n',encoding='ascii')
        for name in ('Setup.exe','Setup.exe.sha256','Setup.release.json'):
            (candidate/name).replace(content.plain(output/name))
    print(json.dumps({'setup':str(output/'Setup.exe'),'bytes':size,'sha256':sha256}))


def refresh_stage(app,desktop_publish):
    """Refresh an uninstalled private build stage; never a loaded game/installation."""
    app,desktop_publish=map(content.plain,(app,desktop_publish))
    if not app.is_relative_to(REPO/'work') or (app/'State/installation.json').exists():
        raise ValueError('Only an uninstalled private stage can be refreshed')
    package=app/'Package'
    raw=json.loads((package/'package.json').read_bytes())
    if raw.get('weplay_ais'):
        # AI pack sources added after the base (rc4.18-dev.1: owner-settings.json),
        # before the completeness check; the loop below only refreshes files the base has.
        missing=[name for name in install.WEPLAY_AI_PACKAGE_TOOLS
                 if not (package/'Tools'/name).exists() and not name.startswith('ai-modding/portraits/')]
        missing+=[name for name in build_package.LOBBY_PACKAGE_TOOLS if not (package/'Tools'/name).exists()]
        for name in missing:
            target=package/'Tools'/name
            target.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(REPO/'tools'/name,target)
        if missing:
            raw['files']=content.inventory(package,('Payload','Runtime','Tools'))
            (package/'package.json').write_text(json.dumps(raw,indent=2)+chr(10),encoding='utf-8')
    manifest=install.package_manifest(package)
    license_sources={'tools/licenses/neo-logistics-puff.txt':REPO/'native/third_party/puff/puff.h',
                     'tools/licenses/neo-logistics-s7packer.txt':REPO/'tools/lan/LICENSE.S7Packer.txt'}
    for name in manifest['files']:
        if name=='tools/d3d11/memory_scan.dll':
            sys.path.insert(0,str(REPO/'tools/d3d11'))
            import memory_guard
            memory_guard.verify_scanner(package/name)
            continue
        if name.startswith('tools/') and name!='tools/license.txt':
            if name.startswith('tools/ai-modding/portraits/'):
                # The AI portraits live in assets/modding (see enable_weplay_ais).
                license_sources[name]=REPO/'assets/modding'/Path(name).name
            source=content.plain(license_sources.get(name,REPO/name))
            shutil.copyfile(source,package/name)
    update_board_catalog(package, manifest)
    manifest['files']=content.inventory(package,('Payload','Runtime','Tools'))
    (package/'package.json').write_text(json.dumps(manifest,indent=2)+'\n',encoding='utf-8')
    install.package_manifest(package)
    for path in desktop_publish.iterdir():
        if path.is_file() and path.suffix in ('.exe','.dll','.json') and path.name.casefold()!='desktop-release.json':
            shutil.copyfile(path,app/path.name)
    release_path=content.plain(app/'desktop-release.json')
    if release_path.is_file():
        release=json.loads(release_path.read_text(encoding='utf-8'))
        release.update(source_state(),package_id=content.fingerprint(manifest['files']))
        if release.get('neo_logistics'):
            release['neo_wire_revision']=NEO_WIRE_REVISION
        release_path.write_text(json.dumps(release,indent=2)+'\n',encoding='utf-8')
    copy_documents(app,platform_independent=manifest.get('platform_independent',False))
    for name in ('LIESMICH.txt','START-HIER.txt'):(package/name).unlink(missing_ok=True)
    return app


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('stage','output','desktop-publish','dotnet','probe','compiler'):parser.add_argument('--'+name,required=True)
    for name in ('base-package','service','adapter','python-zip','dxvk-dll','dxvk-license','memory-scanner'):parser.add_argument('--'+name)
    parser.add_argument('--easytier-runtime',required=True)
    parser.add_argument('--easytier-source',required=True)
    parser.add_argument('--windows-helpers',required=True)
    parser.add_argument('--update-sequence',type=int,default=UPDATE_SEQUENCE)
    parser.add_argument('--update-channel',choices=('stable','preview'),default=UPDATE_CHANNEL)
    parser.add_argument('--game-directory',action='store_true')
    parser.add_argument('--neo-logistics',action='store_true')
    parser.add_argument('--midsummer-profile',action='store_true')
    parser.add_argument('--atmosphere-addon')
    parser.add_argument('--quiet-reshade')
    parser.add_argument('--platform-runtime')
    parser.add_argument('--gold-package')
    parser.add_argument('--gold-adapter')
    parser.add_argument('--crossplay-catalog')
    parser.add_argument('--alternate-renderers',type=Path)
    values=parser.parse_args()
    build(values.stage,values.output,values.desktop_publish,values.dotnet,values.probe,values.compiler,
        base_package=values.base_package,service=values.service,adapter=values.adapter,python_zip=values.python_zip,dxvk_dll=values.dxvk_dll,dxvk_license=values.dxvk_license,memory_scanner=values.memory_scanner,
        easytier_runtime=values.easytier_runtime,easytier_source=values.easytier_source,windows_helpers=values.windows_helpers,update_sequence=values.update_sequence,update_channel=values.update_channel,game_directory=values.game_directory,neo_logistics=values.neo_logistics,midsummer_profile=values.midsummer_profile,atmosphere_addon=values.atmosphere_addon,quiet_reshade=values.quiet_reshade,platform_runtime=values.platform_runtime,gold_package=values.gold_package,gold_adapter=values.gold_adapter,crossplay_catalog=values.crossplay_catalog,alternate_renderers=values.alternate_renderers)
