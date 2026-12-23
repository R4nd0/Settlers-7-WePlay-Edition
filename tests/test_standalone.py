"""Relocation, corruption and ownership boundaries using invented game files."""
import json
import io
import os
from contextlib import redirect_stdout
from pathlib import Path
from types import SimpleNamespace
import shutil
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/installer'), str(Path(__file__).parent)]
import compatibility as content
import desktop_backend as backend
import graphics_choice as choice
import graphics_profile as graphics
import standalone
import test_installer as fixture


class StandaloneTests(unittest.TestCase):
    def setUp(self):
        self.fixture = fixture.InstallerTests()
        self.fixture.setUp()
        self.addCleanup(self.fixture.doCleanups)
        self.root = self.fixture.root / 'export'
        self.app = self.root / 'App'
        self.app.mkdir(parents=True)
        shutil.copytree(self.fixture.package, self.app / 'Package')
        self.instance = 'a' * 32
        container = self.app / 'Instances'
        container.mkdir()
        self.game = container / self.instance
        backend.install.prepare(self.app / 'Package', self.fixture.source, self.game,
                                emit=lambda _: None, publish_starters=False)
        self.data = {'format': standalone.FORMAT, 'instance': self.instance,
                     'package_id': backend.Desktop(self.app).package_id()}
        self.save_descriptor()
        for target, options in [
                ((graphics, 'ensure_closed'), {}),
                ((graphics, '_bundle'), {}),  # Invented bytes, not a real PE image.
                ((backend.Desktop, 'probe'), {'return_value': {'devices': [], 'failure': 'unsupported'}}),
                ((backend.Desktop, 'displays'), {'return_value': []}),
                ((backend.Desktop, 'renderer'), {'return_value': 'native'})]:
            mocked = patch.object(*target, **options)
            mocked.start()
            self.addCleanup(mocked.stop)

    def save_descriptor(self):
        (self.root / standalone.RECORD).write_text(json.dumps(self.data), encoding='utf-8')

    def launcher_snapshot(self, app=None):
        return backend.dispatch(backend.Desktop(app or self.app),
                                {'format':backend.REQUEST,'action':'snapshot','data':{}})

    def test_direct_launcher_adopts_export_without_original_source(self):
        self.fixture.source.rename(self.fixture.root/'source-unavailable')
        with patch.object(backend.install,'source_base',side_effect=AssertionError('source lookup')):
            result=self.launcher_snapshot()
        self.assertTrue(result['installed'])
        self.assertFalse(result['update_available'])
        self.assertEqual(result['current'],str(self.game))

    def test_incoming_preflight_accepts_legacy_backend_without_scoped_cache(self):
        standalone.bind(self.root)
        desktop=backend.Desktop(self.app)
        class LegacyDesktop:
            def __getattr__(self,name):
                if name=='verification':raise AttributeError(name)
                return getattr(desktop,name)
        legacy=LegacyDesktop()
        module=SimpleNamespace(Desktop=lambda app:legacy,graphics=graphics,choice=choice,content=content)
        argv=['standalone.py','--root',str(self.root),'--check-only']
        with patch.object(standalone,'modules',return_value=module),patch.object(sys,'argv',argv), \
                patch.object(desktop,'package_id',wraps=desktop.package_id) as checked,redirect_stdout(io.StringIO()):
            self.assertEqual(standalone.main(),0)
            self.assertTrue(any(call.kwargs=={'full':True} for call in checked.call_args_list))
            # Legacy compatibility must not turn the preflight into a bypass.
            (self.game/'Base/BBA/map.bba').unlink()
            self.assertEqual(standalone.main(),2)

    def test_direct_launcher_relocates_bound_export_and_preserves_saves(self):
        self.launcher_snapshot()
        saves=self.game/'LocalData/saves'
        saves.mkdir(parents=True)
        (saves/'keep.s7s').write_bytes(b'keep save')
        moved=self.fixture.root/'moved export'
        shutil.move(str(self.root),moved)
        self.fixture.source.rename(self.fixture.root/'source-unavailable')
        result=self.launcher_snapshot(moved/'App')
        self.assertTrue(result['installed'])
        self.assertEqual(Path(result['current']),moved/'App/Instances'/self.instance)
        self.assertEqual((Path(result['current'])/'LocalData/saves/keep.s7s').read_bytes(),b'keep save')

    def test_direct_launcher_rejects_incomplete_or_corrupt_export_without_setup(self):
        incomplete=self.root/'EXPORT-INCOMPLETE.txt'
        incomplete.write_text('incomplete')
        with self.assertRaisesRegex(ValueError,'^standalone_invalid$'):self.launcher_snapshot()
        incomplete.unlink()
        (self.root/standalone.RECORD).write_text('{}')
        with self.assertRaisesRegex(ValueError,'^standalone_invalid$'):self.launcher_snapshot()

    def test_normal_launcher_without_export_still_opens_setup(self):
        (self.root/standalone.RECORD).unlink()
        self.assertFalse(self.launcher_snapshot()['installed'])

    def test_fresh_binding_and_relocation_preserve_saves_and_do_not_follow_old_paths(self):
        first = standalone.bind(self.root)
        self.assertEqual(first.game(), self.game)
        self.assertEqual(first.installed()['source'], '')
        saves = self.game / 'LocalData/saves'
        saves.mkdir()
        (saves / '1.s7local').write_bytes(b'personal save')
        # Deliberately retain an obsolete GPU selection in the old location.
        first.write(self.game / choice.CHOICE_FILE, {'format': choice.FORMAT, 'choice': 'Old GPU'})
        moved = self.fixture.root / 'different location'
        shutil.move(str(self.root), moved)
        # Place unrelated data at the old absolute location. Never touch it.
        self.game.mkdir(parents=True)
        sentinel = self.game / 'do-not-touch.txt'
        sentinel.write_bytes(b'foreign data')
        second = standalone.bind(moved)
        self.assertNotEqual(first.owner, second.owner)
        self.assertEqual(second.game(), moved / 'App/Instances' / self.instance)
        self.assertEqual((second.game() / 'LocalData/saves/1.s7local').read_bytes(), b'personal save')
        self.assertIsNone(choice._load_choice(second.game())['choice'])
        self.assertEqual(sentinel.read_bytes(), b'foreign data')
        self.assertEqual(second.installed()['previous'], [])

    def test_repeat_start_keeps_current_graphics_selection(self):
        first = standalone.bind(self.root)
        choice.save_choice(self.game, {'format': choice.FORMAT, 'choice': None, 'simple_menu': False})
        self.assertEqual(standalone.bind(self.root).game(), first.game())
        self.assertFalse(choice._load_choice(self.game)['simple_menu'])

    def test_launcher_update_opens_owned_copy_for_repair_without_original(self):
        desktop=standalone.bind(self.root)
        previous=desktop.installed()
        self.fixture.source.rename(self.fixture.root/'source-unavailable')
        tool=desktop.package/'Tools/installer/start.py'
        tool.write_bytes(tool.read_bytes()+b'\n# fixture package update\n')
        package=desktop.package/'package.json'
        value=json.loads(package.read_text())
        value['files']=content.inventory(desktop.package,('Payload','Runtime','Tools'))
        package.write_text(json.dumps(value))
        self.assertNotEqual(desktop.package_id(),previous['package_id'])
        opened=standalone.bind(self.root)
        self.assertEqual(opened.game(),self.game)
        self.assertEqual(opened.installed(),previous)
        self.assertTrue(opened.snapshot()['update_available'])

    def test_moving_bound_export_after_launcher_update_keeps_it_repairable(self):
        desktop=standalone.bind(self.root)
        old_package=desktop.installed()['package_id']
        saves=self.game/'LocalData/saves';saves.mkdir(parents=True)
        (saves/'keep.s7s').write_bytes(b'pending update save')
        tool=self.app/'Package/Tools/installer/start.py'
        tool.write_bytes(tool.read_bytes()+b'\n# next package fixture\n')
        package=self.app/'Package/package.json';record=json.loads(package.read_bytes())
        record['files']=content.inventory(self.app/'Package',('Payload','Runtime','Tools'))
        package.write_text(json.dumps(record))
        moved=self.fixture.root/'moved pending update'
        shutil.move(str(self.root),moved)
        moved_desktop=standalone.bind(moved)
        self.assertEqual(moved_desktop.game(),moved/'App/Instances'/self.instance)
        self.assertEqual(moved_desktop.installed()['package_id'],old_package)
        self.assertTrue(moved_desktop.snapshot()['update_available'])
        self.assertEqual((moved_desktop.game()/'LocalData/saves/keep.s7s').read_bytes(),b'pending update save')

    def test_setup_preflight_keeps_owned_copy_with_rebuildable_archive_eligible(self):
        standalone.bind(self.root)
        archive=self.game/'Base/BBA/Interface.bba'
        archive.unlink()
        args=['standalone.py','--root',str(self.root),'--check-only']
        report=io.StringIO()
        with patch.object(sys,'argv',args),redirect_stdout(report):
            self.assertEqual(standalone.main(),0,report.getvalue())
        self.assertFalse(archive.exists())
        self.assertIn('Reparaturdaten',report.getvalue())
        (self.game/'Base/BBA/map.bba').unlink()
        with patch.object(sys,'argv',args),redirect_stdout(io.StringIO()):
            self.assertEqual(standalone.main(),2)

    def test_setup_preflight_checks_the_file_list_not_the_bytes(self):
        # Owner decision 2026-12-07: content is verified at every game start.
        standalone.bind(self.root)
        args=['standalone.py','--root',str(self.root),'--check-only']
        (self.game/'Base/BBA/map.bba').write_bytes(b'changed bytes, same name')
        report=io.StringIO()
        with patch.object(sys,'argv',args),redirect_stdout(report), \
                patch.object(content,'verify',side_effect=AssertionError('full re-hash')):
            self.assertEqual(standalone.main(),0,report.getvalue())
        self.assertIn('gueltig',report.getvalue())
        for name in ('Base/unexpected.dat','Base/BBA/map.bba'):
            path=self.game/name
            if name.endswith('unexpected.dat'):path.write_bytes(b'extra')
            else:(self.game/'Base/unexpected.dat').unlink();path.write_bytes(b'')
            with patch.object(sys,'argv',args),redirect_stdout(io.StringIO()):
                self.assertEqual(standalone.main(),2,name)

    def test_setup_preflight_passes_when_only_administrators_can_read_the_launchers_records(self):
        # Setup runs without administrator rights; files written by the elevated launcher can be closed to it.
        standalone.bind(self.root)
        args=['standalone.py','--root',str(self.root),'--check-only']
        closed=self.game/'compatibility.json';state=(self.app/'State/installation.json').read_bytes()
        real_open=Path.open;real_os_open=os.open;denied=[]
        def check(path):
            if Path(str(path).removeprefix('\\\\?\\'))==closed:denied.append(path);raise PermissionError(13,'Access is denied',str(path))
        def path_open(path,*arguments,**options):check(path);return real_open(path,*arguments,**options)
        def os_open(path,*arguments,**options):check(path);return real_os_open(path,*arguments,**options)
        report=io.StringIO()
        with patch.object(sys,'argv',args),redirect_stdout(report),patch.object(Path,'open',path_open),patch.object(os,'open',os_open):
            self.assertEqual(standalone.main(),0,report.getvalue())
        self.assertTrue(denied,'the fixture must hit the real read')
        self.assertEqual((self.app/'State/installation.json').read_bytes(),state)

    def test_installer_preflight_then_package_update_repairs_without_original_and_keeps_saves(self):
        self.assertFalse((self.app/'State/installation.json').exists())
        saves=self.game/'LocalData/saves';saves.mkdir(parents=True)
        (saves/'keep.s7s').write_bytes(b'checkpoint preservation marker')
        # Setup must bind with the old package before replacing its files.
        standalone.bind(self.root)
        self.fixture.source.rename(self.fixture.root/'original-unavailable')
        tool=self.app/'Package/Tools/installer/start.py'
        tool.write_bytes(tool.read_bytes()+b'\n# next installer fixture\n')
        record=self.app/'Package/package.json';manifest=json.loads(record.read_text())
        manifest['files']=content.inventory(self.app/'Package',('Payload','Runtime','Tools'))
        record.write_text(json.dumps(manifest))
        snapshot=self.launcher_snapshot()
        self.assertTrue(snapshot['installed'])
        self.assertTrue(snapshot['update_available'])
        desktop=backend.Desktop(self.app)
        with patch.object(backend.game_detection,'candidates',side_effect=AssertionError('original search')):
            detected=backend.dispatch(desktop,{'format':backend.REQUEST,'action':'detect','data':{}})
        self.assertEqual(detected['sources'],[{'path':str(self.game),'name':'WePlay'}])
        with patch.object(desktop,'clean_old',return_value={'cleaned':0}):
            result=desktop.install_game(self.game)
        self.assertTrue(result['installed'])
        self.assertFalse(result['update_available'])
        self.assertEqual(desktop.installed()['source'],'')
        self.assertEqual((desktop.game()/'LocalData/saves/keep.s7s').read_bytes(),b'checkpoint preservation marker')
        self.assertEqual(standalone.descriptor(self.root)['instance'],desktop.game().name)

    def test_repaired_export_remains_relocatable_without_original(self):
        desktop=standalone.bind(self.root)
        self.fixture.source.rename(self.fixture.root/'original-unavailable')
        with patch.object(desktop,'clean_old',return_value={'cleaned':0}):
            desktop.install_game(self.game)
        current=desktop.game()
        # A deferred old copy remains bounded and relocatable with the export.
        self.assertEqual(standalone.descriptor(self.root)['instance'],current.name)
        moved=self.fixture.root/'repaired-and-moved'
        shutil.move(str(self.root),moved)
        rebound=standalone.bind(moved)
        self.assertEqual(rebound.game().name,current.name)
        self.assertEqual(len(rebound.installed()['previous']),1)
        content.verify(rebound.game())

    def test_corrupt_game_cannot_create_an_installation_record(self):
        (self.game / 'Base/BBA/map.bba').write_bytes(b'corrupt')
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertFalse((self.app / 'State/installation.json').exists())
        self.assertFalse((self.game / 'desktop-owner.json').exists())

    def test_corrupt_runtime_cannot_be_adopted(self):
        (self.game / 'Runtime/python/python.exe').write_bytes(b'corrupt')
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertFalse((self.app / 'State/installation.json').exists())

    def test_self_consistent_foreign_payload_cannot_be_adopted(self):
        (self.game / 'Base/Bin/uplay_r1_loader.dll').write_bytes(b'foreign loader')
        (self.game / 'compatibility.json').write_bytes(graphics.encoded(content.create(self.game)))
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertFalse((self.app / 'State/installation.json').exists())

    def test_package_contract_mismatch_and_traversal_are_rejected(self):
        self.data['package_id'] = 'b' * 64
        self.save_descriptor()
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.data['instance'] = '../outside'
        self.save_descriptor()
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertFalse((self.app / 'State/installation.json').exists())

    def test_external_managed_storage_is_never_rebound(self):
        desktop = standalone.bind(self.root)
        value = desktop.installed()
        value['container'] = str(self.fixture.root / 'external')
        value['previous'] = [{'container': str(self.fixture.root / 'external'), 'instance': 'c' * 32}]
        desktop.write(desktop.state / 'installation.json', value)
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertEqual(desktop.read(desktop.state / 'installation.json'), value)

    def test_overlaid_native_patch_repins_existing_copy_without_original_source(self):
        desktop = standalone.bind(self.root)
        value = desktop.installed()
        value['package_id'] = 'b' * 64
        desktop.write(desktop.state / 'installation.json', value)
        # The ZIP already supplied the complete, current game and manifests.
        with patch.object(backend.install, 'prepare', side_effect=AssertionError('must not prepare again')):
            adopted = standalone.bind(self.root)
        self.assertEqual(adopted.installed()['package_id'], self.data['package_id'])
        self.assertEqual(adopted.installed()['source'], '')

    def test_pristine_zip_overlay_preserves_saves_and_retires_owned_renderer_state(self):
        desktop = standalone.bind(self.root)
        saved = self.game / 'LocalData/saves'
        saved.mkdir(); (saved / '1.s7local').write_bytes(b'personal save')
        profile = self.game / graphics.STATE
        profile.mkdir(); (profile / 'cache').mkdir()
        (profile / 'cache/keep.bin').write_bytes(b'owned graphics cache')
        (self.game / graphics.DLL).write_bytes(b'owned dxvk')
        (self.game / graphics.CONF).write_bytes(graphics.CONFIG)
        with patch.object(graphics, 'DXVK_SHA256', content.digest(self.game / graphics.DLL)):
            adopted = standalone.bind(self.root)
        self.assertEqual(adopted.installed()['source'], '')
        self.assertEqual((saved / '1.s7local').read_bytes(), b'personal save')
        backups = list(profile.parent.glob(profile.name + '-standalone-*'))
        self.assertEqual(len(backups), 1)
        self.assertEqual((backups[0] / 'cache/keep.bin').read_bytes(), b'owned graphics cache')
        self.assertFalse((self.game / graphics.DLL).exists())
        self.assertFalse((self.game / 'standalone-renderer-recovery.json').exists())
        content.verify(self.game)

    def test_unknown_renderer_is_preserved_instead_of_adopted(self):
        standalone.bind(self.root)
        profile = self.game / graphics.STATE; profile.mkdir()
        (self.game / graphics.DLL).write_bytes(b'unknown user renderer')
        with self.assertRaises(ValueError):
            standalone.bind(self.root)
        self.assertEqual((self.game / graphics.DLL).read_bytes(), b'unknown user renderer')
        self.assertTrue(profile.exists())

    def test_owned_renderer_overlay_recovers_after_interrupted_file_removal(self):
        desktop = standalone.bind(self.root)
        profile = self.game / graphics.STATE; profile.mkdir()
        (self.game / graphics.DLL).write_bytes(b'owned dxvk')
        (self.game / graphics.CONF).write_bytes(graphics.CONFIG)
        pinned = content.digest(self.game / graphics.DLL)
        original_unlink = Path.unlink
        def interrupt(path, *args, **kwargs):
            if path == self.game / graphics.CONF:
                raise OSError('invented interruption')
            return original_unlink(path, *args, **kwargs)
        with patch.object(graphics, 'DXVK_SHA256', pinned), patch.object(Path, 'unlink', interrupt):
            with self.assertRaises(OSError):
                standalone.bind(self.root)
        self.assertTrue((self.game / 'standalone-renderer-recovery.json').exists())
        with patch.object(graphics, 'DXVK_SHA256', pinned):
            recovered = standalone.bind(self.root)
        self.assertEqual(recovered.installed()['source'], '')
        content.verify(self.game)

    def test_supported_steam_copy_is_adopted_without_disabling_steam_ownership(self):
        executable = self.game / 'Base/Bin/Settlers7R.exe'
        executable.write_bytes(b'invented original Steam executable')
        steam_hash = content.digest(executable)
        self.data['package_id'] = backend.Desktop(self.app).package_id()
        manifest_path = self.app / 'Package/package.json'
        manifest = json.loads(manifest_path.read_text())
        manifest['steam_history'] = True
        manifest_path.write_bytes(graphics.encoded(manifest))
        (self.game / 'compatibility.json').write_bytes(graphics.encoded(content.create(self.game)))
        with patch.object(backend.install, 'STEAM_EXE', steam_hash), \
                patch.object(backend.install, 'STEAM_ADAPTER_SHA256', manifest['files']['payload/uplay_r1_loader.dll']):
            adopted = standalone.bind(self.root)
        self.assertEqual(adopted.game(), self.game)
        self.assertEqual(executable.read_bytes(), b'invented original Steam executable')

    def test_steam_export_builds_from_supported_original_and_documents_client_requirement(self):
        source_exe = self.fixture.source / 'Base/Bin/Settlers7R.exe'
        source_exe.write_bytes(b'invented original Steam executable')
        steam_hash = content.digest(source_exe)
        manifest = json.loads((self.app / 'Package/package.json').read_text())
        manifest['steam_history'] = True
        (self.app / 'Package/package.json').write_bytes(graphics.encoded(manifest))
        clean = self.fixture.root / 'clean-release-app'; clean.mkdir()
        shutil.copytree(self.app / 'Package', clean / 'Package')
        output = self.fixture.root / 'steam-export'
        with patch.object(backend.install, 'STEAM_EXE', steam_hash), \
                patch.object(backend.install, 'STEAM_ADAPTER_SHA256', manifest['files']['payload/uplay_r1_loader.dll']), \
                redirect_stdout(io.StringIO()):
            standalone.build(clean, self.fixture.source, output)
        info = standalone.descriptor(output)
        exported = output / 'App/Instances' / info['instance']
        self.assertEqual((exported / 'Base/Bin/Settlers7R.exe').read_bytes(), source_exe.read_bytes())
        self.assertFalse((exported / 'LocalData').exists())
        self.assertIn('Steam geoeffnet lassen', (output / 'LIESMICH.txt').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
